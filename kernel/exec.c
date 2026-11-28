// exec.c: replace a process's memory with a new program.
//
// Programs are ELF executables embedded in the kernel image (programs.c).
// Steps: validate the ELF, build a brand-new address space, map each
// PT_LOAD segment with its own permissions (code R+X, data R+W), build the
// user stack with argc/argv, and only then swap it in. If anything fails
// midway, the old program is untouched and exec returns -1.

#include "types.h"
#include "arm.h"
#include "param.h"
#include "memlayout.h"
#include "spinlock.h"
#include "proc.h"
#include "elf.h"
#include "defs.h"

// Copy n bytes of the ELF image into already-mapped user memory at va.
static int loadseg(pagetable_t pt, uint64 va, const uint8 *src, uint64 n)
{
    for (uint64 i = 0; i < n; ) {
        uint64 pa = walkaddr(pt, PGROUNDDOWN(va + i));
        if (!pa)
            return -1;
        uint64 off = (va + i) % PGSIZE;
        uint64 chunk = PGSIZE - off;
        if (chunk > n - i)
            chunk = n - i;
        memmove((void *)(pa + off), src + i, chunk);
        i += chunk;
    }
    return 0;
}

int exec(struct proc *p, const char *name, char **argv)
{
    uint64 size;
    const uint8 *img = find_program(name, &size);
    if (!img)
        return -1;

    struct elfhdr eh;
    if (size < sizeof(eh))
        return -1;
    memmove(&eh, img, sizeof(eh));         // image may not be 8-byte aligned
    if (eh.magic != ELF_MAGIC || eh.ident[0] != ELFCLASS64 ||
        eh.machine != EM_AARCH64 || eh.type != ET_EXEC ||
        eh.phentsize != sizeof(struct proghdr) ||
        eh.phoff + (uint64)eh.phnum * sizeof(struct proghdr) > size)
        return -1;

    pagetable_t pt = uvm_create();
    if (!pt)
        return -1;

    uint64 sz = 0;
    for (int i = 0; i < eh.phnum; i++) {
        struct proghdr ph;
        memmove(&ph, img + eh.phoff + i * sizeof(ph), sizeof(ph));
        if (ph.type != PT_LOAD || ph.memsz == 0)
            continue;
        // Reject anything that could map outside user space or overlap.
        if (ph.filesz > ph.memsz || ph.vaddr % PGSIZE != 0 ||
            ph.vaddr + ph.memsz < ph.vaddr || ph.vaddr < sz ||
            ph.vaddr + ph.memsz > USER_TOP - USER_STACK_PAGES * PGSIZE ||
            ph.off + ph.filesz > size)
            goto bad;
        int perm = PERM_R;
        if (ph.flags & PF_W) perm |= PERM_W;
        if (ph.flags & PF_X) perm |= PERM_X;
        if ((perm & PERM_W) && (perm & PERM_X))
            goto bad;                      // W^X for user programs too
        if (uvm_alloc(pt, ph.vaddr, ph.vaddr + ph.memsz, perm) == 0)
            goto bad;
        if (loadseg(pt, ph.vaddr, img + ph.off, ph.filesz) < 0)
            goto bad;
        sz = PGROUNDUP(ph.vaddr + ph.memsz);   // pages past filesz stay zero (.bss)
    }
    if (sz == 0)
        goto bad;

    // User stack: USER_STACK_PAGES pages just below USER_TOP. The page below
    // it is left unmapped as a guard, so a stack overflow faults.
    uint64 stack_base = USER_STACK_TOP - USER_STACK_PAGES * PGSIZE;
    if (uvm_alloc(pt, stack_base, USER_STACK_TOP, PERM_R | PERM_W) == 0)
        goto bad;

    // Push the argument strings, then the argv[] array pointing at them.
    uint64 sp = USER_STACK_TOP;
    uint64 uargv[MAXARG + 1];
    int argc;
    for (argc = 0; argv[argc]; argc++) {
        if (argc >= MAXARG)
            goto bad;
        uint64 len = strlen(argv[argc]) + 1;
        sp = (sp - len) & ~15UL;           // AArch64 keeps sp 16-byte aligned
        if (sp < stack_base || copyout(pt, sp, argv[argc], len) < 0)
            goto bad;
        uargv[argc] = sp;
    }
    uargv[argc] = 0;
    sp = (sp - (argc + 1) * sizeof(uint64)) & ~15UL;
    if (sp < stack_base || copyout(pt, sp, uargv, (argc + 1) * sizeof(uint64)) < 0)
        goto bad;

    // Point of no return: commit the new image.
    const char *last = name;
    for (const char *s = name; *s; s++)
        if (*s == '/')
            last = s + 1;
    safestrcpy(p->name, last, sizeof(p->name));

    pagetable_t old = p->pagetable;
    p->pagetable = pt;
    p->sz = p->heap_base = sz;             // heap starts right after the program
    memset(p->tf, 0, sizeof(*p->tf));
    p->tf->elr = eh.entry;                 // eret jumps here
    p->tf->sp_el0 = sp;
    p->tf->spsr = 0;                       // EL0t with interrupts enabled
    p->tf->x[0] = argc;                    // main(argc, argv)
    p->tf->x[1] = sp;

    if (p == myproc())
        switch_uvm(p);
    uvm_free(old, p->asid);                // also flushes this ASID from the TLB
    return argc;                           // syscall return value lands in x0

bad:
    uvm_free(pt, p->asid);
    return -1;
}
