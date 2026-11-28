// vm.c: virtual memory, i.e. page tables and the MMU.
//
// Translation regime: 39-bit virtual addresses (TCR.T0SZ = 25), 4 KB pages,
// so a walk starts at level 1:
//
//   VA[38:30] -> L1 index (1 GB each)
//   VA[29:21] -> L2 index (2 MB each)
//   VA[20:12] -> L3 index (4 KB pages)
//   VA[11:0]  -> offset in page
//
// Every address space (the kernel's and each process's) is one L1 table in
// TTBR0_EL1:
//   L1[0] -> a per-process L2: user pages below USER_TOP, plus device blocks
//   L1[1] -> the kernel's L2 for RAM, shared by every process (EL1-only)
//
// The kernel image is mapped with 4 KB pages so it can be W^X:
//   .text = read-only + executable, .rodata = read-only, everything else = no-execute.
// The rest of RAM uses 2 MB blocks (fewer TLB entries).

#include "types.h"
#include "arm.h"
#include "param.h"
#include "memlayout.h"
#include "mmu.h"
#include "proc.h"
#include "defs.h"

extern char __kernel_start[], etext[], erodata[], end[];

#define NKL3 4   // L3 tables for the kernel image: enough for an 8 MB image

static pte_t kpgtbl[512]        __attribute__((aligned(4096)));  // L1
static pte_t k_l2_low[512]      __attribute__((aligned(4096)));  // 0-1 GB: devices
static pte_t k_l2_ram[512]      __attribute__((aligned(4096)));  // 1-2 GB: RAM
static pte_t k_l3[NKL3][512]    __attribute__((aligned(4096)));

#define KNORMAL (PTE_AF | PTE_SH_INNER | PTE_ATTR(MAIR_NORMAL) | PTE_UXN)
#define KDEVICE (PTE_AF | PTE_ATTR(MAIR_DEVICE) | PTE_UXN | PTE_PXN)

static void map_kernel_page(pte_t *l3, uint64 pa)
{
    uint64 flags = KNORMAL | PTE_PAGE;
    if (pa >= (uint64)__kernel_start && pa < (uint64)etext)
        flags |= PTE_AP_RO;                    // code: read-only, executable
    else if (pa >= (uint64)etext && pa < (uint64)erodata)
        flags |= PTE_AP_RO | PTE_PXN;          // constants: read-only, no-exec
    else
        flags |= PTE_PXN;                      // data: read-write, no-exec
    l3[PX(L3_SHIFT, pa)] = pa | flags;
}

// Build the kernel page table (once, on CPU 0, MMU still off).
void kvm_init(void)
{
    k_l2_low[PX(L2_SHIFT, GICD_BASE)]  = GICD_BASE  | PTE_BLOCK | KDEVICE;
    k_l2_low[PX(L2_SHIFT, UART0_BASE)] = UART0_BASE | PTE_BLOCK | KDEVICE;
    kpgtbl[0] = (uint64)k_l2_low | PTE_TABLE;

    uint64 kend = PGROUNDUP((uint64)end);
    int nl3 = 0;
    for (uint64 blk = RAM_BASE; blk < RAM_END; blk += BLOCK_2M) {
        if (blk < kend) {                      // this 2 MB holds kernel image
            if (nl3 == NKL3)
                panic("kvm_init: kernel image too big");
            pte_t *l3 = k_l3[nl3++];
            for (uint64 pa = blk; pa < blk + BLOCK_2M; pa += PGSIZE)
                map_kernel_page(l3, pa);
            k_l2_ram[PX(L2_SHIFT, blk)] = (uint64)l3 | PTE_TABLE;
        } else {
            k_l2_ram[PX(L2_SHIFT, blk)] = blk | PTE_BLOCK | KNORMAL | PTE_PXN;
        }
    }
    kpgtbl[PX(L1_SHIFT, RAM_BASE)] = (uint64)k_l2_ram | PTE_TABLE;
}

// On every CPU: program the MMU registers and turn it on.
// The kernel is identity-mapped, so the next instruction's address is
// still valid after the switch.
void kvm_init_cpu(void)
{
    // MAIR: attribute 0 = Device-nGnRnE (0x00), attribute 1 = Normal WB (0xff)
    write_sysreg(mair_el1, 0xffUL << (8 * MAIR_NORMAL));

    uint64 ips = read_sysreg(id_aa64mmfr0_el1) & 0xf;   // physical address size
    if (ips > 5)
        ips = 5;
    uint64 tcr = 25UL                // T0SZ: 2^(64-25) = 512 GB of VA
               | (1UL << 8)          // IRGN0: table walks are inner write-back
               | (1UL << 10)         // ORGN0: outer write-back
               | (3UL << 12)         // SH0: inner shareable
               | (0UL << 14)         // TG0: 4 KB granule
               | (25UL << 16)        // T1SZ (unused)
               | (1UL << 23)         // EPD1: no TTBR1 walks, high half is unused
               | (ips << 32);        // IPS
    write_sysreg(tcr_el1, tcr);
    write_sysreg(ttbr0_el1, (uint64)kpgtbl);     // ASID 0 = kernel
    isb();
    asm volatile("tlbi vmalle1\n dsb nsh" ::: "memory");
    isb();

    uint64 sctlr = read_sysreg(sctlr_el1);
    sctlr |= (1 << 0)      // M: MMU on
           | (1 << 2)      // C: data cache on
           | (1 << 12);    // I: instruction cache on
    sctlr &= ~((1UL << 1)  // A: no strict alignment checks
            | (1UL << 19)); // WXN: we set execute permissions ourselves
    write_sysreg(sctlr_el1, sctlr);
    isb();
}

// ---------- user address spaces ----------

static int is_table(pte_t e) { return (e & PTE_TYPE_MASK) == PTE_TABLE; }

// A fresh address space: no user pages, kernel + devices mapped EL1-only.
pagetable_t uvm_create(void)
{
    pagetable_t l1 = kalloc();
    if (!l1)
        return 0;
    pte_t *l2 = kalloc();
    if (!l2) {
        kfree(l1);
        return 0;
    }
    l2[PX(L2_SHIFT, GICD_BASE)]  = k_l2_low[PX(L2_SHIFT, GICD_BASE)];
    l2[PX(L2_SHIFT, UART0_BASE)] = k_l2_low[PX(L2_SHIFT, UART0_BASE)];
    l1[0] = (uint64)l2 | PTE_TABLE;
    l1[PX(L1_SHIFT, RAM_BASE)] = (uint64)k_l2_ram | PTE_TABLE;   // shared
    return l1;
}

// Find the L3 entry for user address va, creating the L3 table if asked.
static pte_t *walk(pagetable_t l1, uint64 va, int alloc)
{
    if (va >= USER_TOP)
        return 0;
    pte_t *l2 = (pte_t *)PTE_ADDR(l1[0]);
    pte_t *e = &l2[PX(L2_SHIFT, va)];
    if (!is_table(*e)) {
        if (!alloc)
            return 0;
        pte_t *l3 = kalloc();
        if (!l3)
            return 0;
        *e = (uint64)l3 | PTE_TABLE;
    }
    pte_t *l3 = (pte_t *)PTE_ADDR(*e);
    return &l3[PX(L3_SHIFT, va)];
}

static uint64 user_pte_flags(int perm)
{
    uint64 f = PTE_PAGE | PTE_AF | PTE_SH_INNER | PTE_ATTR(MAIR_NORMAL)
             | PTE_NG | PTE_AP_EL0 | PTE_PXN;  // kernel never runs user code
    if (!(perm & PERM_W)) f |= PTE_AP_RO;
    if (!(perm & PERM_X)) f |= PTE_UXN;
    return f;
}

// Map one user page. New mappings need no TLB flush: the TLB never caches
// an entry that faulted. A barrier makes the table write visible to the walker.
int uvm_map(pagetable_t pt, uint64 va, uint64 pa, int perm)
{
    pte_t *e = walk(pt, va, 1);
    if (!e)
        return -1;
    if (*e & PTE_VALID)
        panic("uvm_map: %lx already mapped", va);
    *e = pa | user_pte_flags(perm);
    asm volatile("dsb ishst" ::: "memory");
    return 0;
}

// Grow user memory from oldsz to newsz with fresh zeroed pages.
// Returns newsz, or 0 on failure (with nothing left allocated).
uint64 uvm_alloc(pagetable_t pt, uint64 oldsz, uint64 newsz, int perm)
{
    if (newsz <= oldsz)
        return oldsz;
    for (uint64 a = PGROUNDUP(oldsz); a < newsz; a += PGSIZE) {
        void *mem = kalloc();
        if (!mem || uvm_map(pt, a, (uint64)mem, perm) < 0) {
            if (mem)
                kfree(mem);
            uvm_dealloc(pt, a, oldsz);
            return 0;
        }
    }
    return newsz;
}

// Shrink user memory from oldsz down to newsz. Caller flushes the TLB.
uint64 uvm_dealloc(pagetable_t pt, uint64 oldsz, uint64 newsz)
{
    for (uint64 a = PGROUNDUP(newsz); a < PGROUNDUP(oldsz); a += PGSIZE) {
        pte_t *e = walk(pt, a, 0);
        if (e && (*e & PTE_VALID)) {
            kfree((void *)PTE_ADDR(*e));
            *e = 0;
        }
    }
    return newsz;
}

// Free every user page, the tables, and stale TLB entries for this ASID.
void uvm_free(pagetable_t pt, uint64 asid)
{
    pte_t *l2 = (pte_t *)PTE_ADDR(pt[0]);
    for (uint64 i = 0; i < PX(L2_SHIFT, USER_TOP); i++) {
        if (!is_table(l2[i]))
            continue;
        pte_t *l3 = (pte_t *)PTE_ADDR(l2[i]);
        for (int j = 0; j < 512; j++)
            if (l3[j] & PTE_VALID)
                kfree((void *)PTE_ADDR(l3[j]));
        kfree(l3);
    }
    kfree(l2);
    kfree(pt);
    tlb_flush_asid(asid);
}

// fork(): give the child its own copy of every user page (no copy-on-write).
int uvm_copy(pagetable_t from, pagetable_t to)
{
    pte_t *l2 = (pte_t *)PTE_ADDR(from[0]);
    for (uint64 i = 0; i < PX(L2_SHIFT, USER_TOP); i++) {
        if (!is_table(l2[i]))
            continue;
        pte_t *l3 = (pte_t *)PTE_ADDR(l2[i]);
        for (uint64 j = 0; j < 512; j++) {
            if (!(l3[j] & PTE_VALID))
                continue;
            uint64 va = (i << L2_SHIFT) | (j << L3_SHIFT);
            void *mem = kalloc();
            if (!mem)
                return -1;                 // caller frees `to`
            memcpy(mem, (void *)PTE_ADDR(l3[j]), PGSIZE);
            pte_t *e = walk(to, va, 1);
            if (!e) {
                kfree(mem);
                return -1;
            }
            *e = (uint64)mem | (l3[j] & ~0x0000fffffffff000UL);   // same flags
        }
    }
    asm volatile("dsb ishst" ::: "memory");
    return 0;
}

// Number of user pages mapped (for ps).
uint64 uvm_pages(pagetable_t pt)
{
    uint64 n = 0;
    pte_t *l2 = (pte_t *)PTE_ADDR(pt[0]);
    for (uint64 i = 0; i < PX(L2_SHIFT, USER_TOP); i++) {
        if (!is_table(l2[i]))
            continue;
        pte_t *l3 = (pte_t *)PTE_ADDR(l2[i]);
        for (int j = 0; j < 512; j++)
            if (l3[j] & PTE_VALID)
                n++;
    }
    return n;
}

// Physical address behind user address va, or 0 if not a user page.
// The kernel uses this instead of touching user pointers directly, so a bad
// pointer in a syscall argument returns an error instead of crashing the kernel.
uint64 walkaddr(pagetable_t pt, uint64 va)
{
    pte_t *e = walk(pt, va, 0);
    if (!e || !(*e & PTE_VALID) || !(*e & PTE_AP_EL0))
        return 0;
    return PTE_ADDR(*e);
}

int copyout(pagetable_t pt, uint64 dstva, const void *src, uint64 len)
{
    while (len > 0) {
        uint64 va0 = PGROUNDDOWN(dstva);
        pte_t *e = walk(pt, va0, 0);
        if (!e || !(*e & PTE_VALID) || !(*e & PTE_AP_EL0) || (*e & PTE_AP_RO))
            return -1;
        uint64 n = PGSIZE - (dstva - va0);
        if (n > len) n = len;
        memmove((void *)(PTE_ADDR(*e) + (dstva - va0)), src, n);
        len -= n; src = (const char *)src + n; dstva += n;
    }
    return 0;
}

int copyin(pagetable_t pt, void *dst, uint64 srcva, uint64 len)
{
    while (len > 0) {
        uint64 va0 = PGROUNDDOWN(srcva);
        uint64 pa0 = walkaddr(pt, va0);
        if (!pa0)
            return -1;
        uint64 n = PGSIZE - (srcva - va0);
        if (n > len) n = len;
        memmove(dst, (void *)(pa0 + (srcva - va0)), n);
        len -= n; dst = (char *)dst + n; srcva += n;
    }
    return 0;
}

// Copy a NUL-terminated string of at most max bytes (including the NUL).
int copyinstr(pagetable_t pt, char *dst, uint64 srcva, uint64 max)
{
    while (max > 0) {
        uint64 va0 = PGROUNDDOWN(srcva);
        uint64 pa0 = walkaddr(pt, va0);
        if (!pa0)
            return -1;
        uint64 n = PGSIZE - (srcva - va0);
        if (n > max) n = max;
        char *s = (char *)(pa0 + (srcva - va0));
        for (; n > 0; n--, max--, dst++, s++, srcva++) {
            *dst = *s;
            if (*s == 0)
                return 0;
        }
    }
    return -1;                             // no NUL within max bytes
}

// ---------- switching address spaces ----------

// TTBR0 holds the table address and, in bits 63:48, the ASID. Each process
// has its own ASID, so its TLB entries survive switches and we never flush
// the whole TLB on a context switch.
void switch_uvm(struct proc *p)
{
    write_sysreg(ttbr0_el1, (uint64)p->pagetable | (p->asid << 48));
    isb();
}

void switch_kvm(void)
{
    write_sysreg(ttbr0_el1, (uint64)kpgtbl);
    isb();
}

// Drop one ASID's TLB entries on every CPU ("is" = inner shareable).
// Needed before an ASID is reused by a new address space.
void tlb_flush_asid(uint64 asid)
{
    asm volatile("dsb ishst\n"
                 "tlbi aside1is, %0\n"
                 "dsb ish\n"
                 "isb" ::"r"(asid << 48) : "memory");
}
