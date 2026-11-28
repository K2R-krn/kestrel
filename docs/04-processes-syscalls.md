# Phase 4: Processes, context switching, syscalls, user space

**Files:** `kernel/proc.c`, `kernel/swtch.S`, `kernel/syscall.c`, `kernel/exec.c`, `kernel/console.c`, `user/*`

## A process

`struct proc` (`proc.h`) holds: state (`USED → RUNNABLE ⇄ RUNNING → ZOMBIE`, plus `SLEEPING`), pid, parent, its **page table + ASID**, heap end (`sz`), a 16 KB **kernel stack**, the **trapframe** (saved user registers, at the top of that stack), and a **context** (saved kernel registers for `swtch`).

Every process has two stacks: a user stack (in its address space) and a kernel stack (used while it's inside a syscall or interrupt). A process blocked in `read()` is literally a kernel stack frozen mid-function.

## Context switch

`swtch(old, new)` (`swtch.S`) saves `x19–x30` and `sp` into `*old`, loads them from `*new`, and `ret`s. Only callee-saved registers are needed: `swtch` is called like a normal C function, so the compiler already saved x0–x18 at the call site if it needed them. Loading a different `sp` and `x30` means the `ret` "returns" into the other thread, wherever it last called `swtch`.

Each CPU has a scheduler thread (on its boot stack). Switching processes A → B is always **A → scheduler → B**:

```
A: yield() → sched() → swtch(&A->context, &cpu->context)
                                   scheduler: switch_kvm(); pick B; switch_uvm(B)
                                   swtch(&cpu->context, &B->context) → B continues
```

## A new process's first run

`allocproc()` points the new context's `lr` at `forkret` and its `sp` at the trapframe. The first `swtch` into it lands in `forkret`, which releases the scheduler's lock and calls `trapret(tf)`: set `sp = tf`, restore all registers, `eret`. The trapframe says where to go: `ELR = entry point` (from exec) or "right after the `svc`" (fork's copy of the parent), and `SPSR = 0` = EL0, interrupts enabled.

## System calls

User side (`usys.S`): `mov x8, #N; svc #0; ret`. That's the Linux ARM64 convention: number in x8, arguments in x0–x5, result in x0.
Kernel side: `svc` → vector `0x400` → save trapframe → `user_trap()` sees `EC == 0x15` → `syscall()` indexes a table by `tf->x[8]`, and the handler reads arguments from `tf->x[0..]` and its return value is written to `tf->x[0]`. When the trap returns, the user sees it in x0.

The 18 calls: `fork exit wait read write getpid exec sleep uptime yield sbrk kill ps cpuid shutdown meminfo progs ncpu`.

## fork / exec / exit / wait

- **fork**: new slot, copy every user page (`uvm_copy`), copy the trapframe, set the child's `x0 = 0`. Same code continues in two processes, which differ only in the return value.
- **exec** (`exec.c`): validate the ELF header (magic, 64-bit, AArch64, executable, header bounds). Build a **new** address space and map each `PT_LOAD` segment with its own permissions; reject any W+X segment. Map a 16 KB stack under an unmapped guard page and copy argv strings plus the `argv[]` array onto it. Only then swap page tables and free the old ones. If any step fails, the old program is untouched and `exec` returns -1.
- **exit**: give orphaned children to `init`, wake the parent, become a `ZOMBIE`, and switch away for good. A zombie can't free its own kernel stack while running on it, which is one reason the *parent* frees it in `wait`.
- **wait**: scan for a zombie child; if found, copy out its status, free it (`freeproc` → `uvm_free` + ASID flush) and return its pid. Otherwise `sleep` until a child exits.

The subtle part is in the scheduler: after a process switches back, the scheduler switches `TTBR0` to the kernel's own table **before** releasing the process-table lock. If that process just exited, its parent (on another core) could free that page table the moment the lock is released, while this core still had it loaded.

## sleep / wakeup and the lost-wakeup problem

```c
acquire(&tickslock);
while (ticks - t0 < n)
    sleep(&ticks, &tickslock);   // atomically: release tickslock, go to sleep
```

The race: if `sleep` released `tickslock` *before* marking the process asleep, the timer could `wakeup(&ticks)` in between, finding nobody asleep, and the wakeup would be lost forever. `sleep()` takes the process-table lock *before* dropping `tickslock`. `wakeup()` needs that same lock, so it can't run until the process is fully asleep. The same pattern guards console input and `wait`.

## The terminal

The UART interrupt feeds bytes to `console_intr`, which echoes them, handles backspace and Ctrl-U, and only wakes `read()` when a full line (Enter), Ctrl-D, or a full buffer arrives: canonical mode, like a Unix tty. Ctrl-P dumps the process table from interrupt context.

## User space

`crt0.S` calls `main(argc, argv)` (exec already put them in x0/x1) then `exit`. `ulib.c` has string functions, `printf` (one `write` per call, so lines from concurrent processes don't interleave), and a first-fit `malloc` that splits blocks and coalesces neighbours on `free`. The shell parses a line, `fork`s, the child `exec`s, the parent `wait`s, or doesn't, for `&` background jobs. `init` (pid 1) restarts the shell if it exits and reaps orphans.

## Interview questions

**Q: Process vs thread?** A process has its own address space; threads share one. Here each process has exactly one thread. Adding threads means splitting `struct proc` into an address-space part and a per-thread part (kernel stack, trapframe, context).

**Q: Why does fork return twice?** It returns once in each process. Both have identical registers except `x0`, which the kernel set to the child's pid in the parent and 0 in the child.

**Q: What's a zombie and why do they exist?** A process that has exited but whose parent hasn't called `wait` yet. Its slot holds the exit status. If init didn't reap orphans, they would fill the process table (the `process table limit` test fills it on purpose).

**Q: Why can't the kernel trust a user pointer?** It could point at kernel memory (to read secrets or overwrite them) or be unmapped (crashing the kernel). We translate through the user's page table and check the page's EL0 permission bit.

**Q: Why only save callee-saved registers in swtch?** Under the AAPCS64 calling convention, the caller already assumes x0–x18 are clobbered by any call. User registers are saved separately in the trapframe.

**Q: How does preemption work end to end?** Timer fires → IRQ from EL0 → `user_irq` → `yield()` → state `RUNNABLE`, `sched()` → scheduler picks the next process. Later the scheduler picks this one again and `swtch` returns into `yield()`, back up through `user_irq`, and `eret` resumes user code at the exact instruction it was interrupted on.

**Q: What does exec need to do about the TLB?** The new address space reuses the process's ASID, so after switching `TTBR0` to the new table, any entries cached for the old one must go: `uvm_free(old)` ends with `tlbi aside1is`.
