# Phase 3: Physical memory, page tables, MMU

**Files:** `kernel/kalloc.c`, `kernel/vm.c`, `kernel/mmu.h`, `kernel/memlayout.h`

## Physical page allocator

All RAM after the kernel image (`end` → `0x48000000`) is cut into 4 KB pages on a singly linked free list. The `next` pointer lives *inside* the free page, so the bookkeeping costs zero extra memory. `kalloc` pops (and zeroes), `kfree` pushes: O(1). Freed pages are filled with `0x01` so a use-after-free reads obvious garbage instead of plausible old data. A spinlock protects the list. A per-CPU free list cache would scale better.

## Translation: how an address is looked up

With `TCR_EL1.T0SZ = 25`, virtual addresses are 39 bits; with a 4 KB granule the walk starts at **level 1**:

```
 38        30 29        21 20        12 11          0
+------------+------------+------------+-------------+
|  L1 index  |  L2 index  |  L3 index  | page offset |
+------------+------------+------------+-------------+
   1 GB each    2 MB each    4 KB each
```

Each table is one 4 KB page of 512 eight-byte entries. An L1 or L2 entry is either a **table** pointer (next level) or a **block** (maps 1 GB / 2 MB directly). An L3 entry maps a 4 KB **page**. Key descriptor bits (`mmu.h`):

| Bits | Meaning |
|---|---|
| `AttrIndx[4:2]` | index into `MAIR_EL1`: 0 = Device-nGnRnE (MMIO), 1 = Normal write-back cacheable |
| `AP[7:6]` | bit 6: EL0 may access; bit 7: read-only |
| `SH[9:8]` | inner shareable: coherent between cores |
| `AF` (10) | access flag. If 0, first access faults (lets an OS track page usage). We set it |
| `nG` (11) | not global: the TLB entry is tagged with the current ASID |
| `PXN` (53) / `UXN` (54) | kernel / user may not execute |

## The address-space layout

```
0x0000_0000 ┐
            │ user space (0 - 128 MB), per process
            │   0x0040_0000  program: .text R+X | .rodata R | .data/.bss R+W
            │   ...          heap (sbrk) grows up
            │   0x07ff_b000  guard page (unmapped)
            │   0x07ff_c000  stack, 16 KB, grows down
0x0800_0000 ┤ GIC, UART: Device memory, EL1 only
0x4000_0000 ┤ RAM, identity-mapped (VA == PA), EL1 only
            │   kernel .text   read-only + executable
            │   kernel .rodata read-only, no-exec
            │   everything else read-write, no-exec
0x4800_0000 ┘
```

Every process's L1 table points its RAM slot at **the same kernel L2 table**, so the kernel is mapped in every address space at the same addresses (but EL1-only). Entering the kernel therefore never needs a page-table switch. A user program touching that range takes a *permission* fault (`usertests` checks this).

## Turning the MMU on (`kvm_init_cpu`)

1. `MAIR_EL1`: define attribute 0 = Device, 1 = Normal.
2. `TCR_EL1`: T0SZ = 25, 4 KB granule, table walks cacheable and inner shareable, `EPD1` = don't use TTBR1 at all, `IPS` = physical address size from `ID_AA64MMFR0_EL1`.
3. `TTBR0_EL1` = kernel L1 table, ASID 0.
4. `isb`, invalidate the TLB, `dsb`, `isb`.
5. Set `SCTLR_EL1.M/C/I` (MMU, data cache, instruction cache), then `isb`.

Because the kernel is identity-mapped, the instruction after the `msr sctlr_el1` is at the same address in the new world.

## W^X for the kernel

The 2 MB regions holding the kernel image are mapped with 4 KB L3 pages so each section gets its own permissions: code is read-only, data is non-executable. A stray write into kernel code is caught immediately. (I tested this in phase 3 by writing to `kmain`: `permission fault ... FAR=401013c4`.) The rest of RAM uses 2 MB blocks, which costs fewer TLB entries.

## ASIDs: why context switches don't flush the TLB

`TTBR0_EL1` bits 63:48 hold an **ASID**. Every user mapping has `nG` set, so its TLB entry is tagged with that ASID and only matches while that ASID is current. Switching processes is just `msr ttbr0_el1` + `isb`. Each process keeps its warm TLB entries across switches. Kernel mappings are global (`nG` = 0) and shared by everyone.

The catch: when an ASID is **reused** (a process slot is freed and a new process gets it), the old entries must go. `uvm_free` runs `tlbi aside1is, <asid>`: invalidate by ASID, **inner shareable**, i.e. broadcast to every core. `sbrk` shrinking does the same, because unmapping a page while a stale TLB entry still maps it would let the process keep using freed memory.

## Touching user memory from the kernel safely

Syscalls never dereference a user pointer. `copyin`/`copyout`/`copyinstr` walk the process's page table in software, check the page is a *user* page (and writable, for `copyout`), and copy through the physical address. A bad pointer returns -1 instead of faulting in the kernel. `write(1, (void*)0x40100000, 10)` is tested and returns -1. (Linux instead lets the access fault and fixes it up with an exception table. That's faster, but more machinery.)

## Barriers used here

- `dsb ishst` after writing a page-table entry: make the write visible to the hardware table walker on all cores before anyone relies on it.
- `tlbi ...; dsb ish; isb` after unmapping: the `dsb` waits until every core finished the invalidation, and the `isb` makes this core refetch with the new state.
- Adding a mapping needs no TLB flush: AArch64 TLBs never cache an entry that faulted.

## Interview questions

**Q: Why multi-level page tables instead of one flat array?** A flat table for 39-bit VAs with 4 KB pages would need 2^27 entries × 8 B = 1 GB per process. Levels let unmapped regions cost nothing: here a small process uses four tables: L1, L2, one L3 for its code and data, one L3 for its stack.

**Q: What's a TLB, and what invalidates it?** A cache of recent translations. You must invalidate entries when you remove or change a mapping (not when adding one). Options: by VA (`tlbi vae1is`), by ASID (`aside1is`), or everything (`vmalle1is`).

**Q: Why do we need ASIDs?** Without them, every context switch must flush the whole TLB, and the new process starts cold. With them, entries from several processes coexist.

**Q: Blocks vs pages?** A 2 MB block uses one TLB entry where 4 KB pages would use 512. That's why the bulk of kernel RAM uses blocks. Pages give fine-grained permissions, which is why the kernel image uses them.

**Q: What memory type do device registers need, and why?** Device-nGnRnE: no gathering (merging writes), no reordering, no early write acknowledgement. Caching a UART status register would mean spinning on a stale value forever.

**Q: What happens if two cores modify the same page table?** Here a page table is only changed by its own process (in its syscalls) or before it runs, so there's no sharing. The shared kernel L2 is never modified after boot.

**Q: How would copy-on-write fork work here?** Map both parent and child pages read-only and bump a per-page reference count. On a write permission fault (EC `0x24`, `ESR.WnR` = 1), allocate a copy, map it R+W, `tlbi vae1is` that page, and return to re-execute the store.
