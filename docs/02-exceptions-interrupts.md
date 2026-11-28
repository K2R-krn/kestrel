# Phase 2: Exceptions, GIC, timer

**Files:** `kernel/vectors.S`, `kernel/trap.c`, `kernel/gic.c`, `kernel/timer.c`, `kernel/uart.c`

## The vector table

`VBAR_EL1` points at a 2 KB-aligned table of 16 slots, 128 bytes each. The CPU picks the slot by *where* the exception came from and *what kind* it is:

| Offset | Source | Used for |
|---|---|---|
| 0x000–0x180 | current EL, using SP_EL0 | never (we always use SP_EL1 in the kernel) → panic |
| 0x200 / 0x280 | current EL, SP_EL1: sync / IRQ | **kernel bugs** / interrupts while idle |
| 0x400 / 0x480 | lower EL, AArch64: sync / IRQ | **syscalls and user faults** / **preemption** |
| 0x600–0x780 | lower EL, AArch32 | not supported → panic |

On an exception the CPU stores the return PC in `ELR_EL1` and PSTATE in `SPSR_EL1`, masks interrupts, switches to `SP_EL1`, and jumps to the slot. The *cause* is in `ESR_EL1` (bits 31:26 = exception class: `0x15` = `svc`, `0x24` = data abort from EL0, …) and a faulting address in `FAR_EL1`.

## The trapframe

Each slot branches to a handler that pushes all 31 general registers plus `SP_EL0`, `ELR_EL1` and `SPSR_EL1`: 34 × 8 = **272 bytes = 17 × 16**. The size matters because AArch64 requires `sp` to be 16-byte aligned whenever it's used for a memory access. The handler passes `sp` (now a `struct trapframe *`) to C, and on return pops everything and `eret`s.

For a user process this frame always sits at the very top of its kernel stack, because a user program can only enter the kernel when that stack is empty. That's why `p->tf` is a fixed address and the syscall code can read arguments from `p->tf->x[0..5]`.

## Fault reporting

`trap.c` decodes `ESR`: exception class, then for aborts the fault status code (translation fault = not mapped, permission fault, access flag, alignment) and whether it was a read or write (`ESR.WnR`). A user fault prints one line and kills the process:

```
[kernel] pid 4 (crash): translation fault (address not mapped) on read of 0 at pc 4017f8 -> killed
```

A kernel fault is a bug, so it panics with ESR/FAR/ELR/LR, enough to find the line with `llvm-addr2line -e build/kernel.elf <ELR>`.

## GICv2: the interrupt controller

- **Distributor (GICD, 0x08000000)**: one per system. Enables interrupts, sets priorities, and routes shared interrupts to CPUs (`ITARGETSR`).
- **CPU interface (GICC, 0x08010000)**: one per core. Read `IAR` to *acknowledge* (it returns the interrupt ID and marks it active), write `EOIR` when done.

Interrupt IDs: 0–15 SGIs (core-to-core), 16–31 **PPIs** (private to one core: each core's timer is PPI 30), 32+ **SPIs** (shared devices: the UART is 33). Registers for IDs 0–31 are *banked*: each core sees its own copy, so every core runs `gic_init_cpu()` itself. ID 1023 means "spurious" (someone else already took it): no EOI.

## The generic timer

Every core has its own EL1 physical timer. `CNTFRQ_EL0` gives the counter frequency (62.5 MHz on QEMU). Writing `CNTP_TVAL_EL0 = freq / 100` makes it fire in 10 ms; the handler reloads it. That gives **100 Hz ticks per core**. CPU 0 also increments the global `ticks` counter and wakes anyone in `sleep()`. On the other cores the tick's only job is preemption.

## Why the kernel runs with interrupts off

Interrupts are masked (`DAIF.I`) whenever we're in the kernel, except in the scheduler's idle loop. A timer tick in user mode means "time slice over" and calls `yield()`. A tick in the kernel only updates the clock. So kernel code is never preempted, which removes a whole class of races. The trade-off: a long syscall delays scheduling on that core. Linux makes the opposite choice (`CONFIG_PREEMPT`) and pays for it with preempt counts everywhere.

## Interview questions

**Q: Synchronous vs asynchronous exception?** Synchronous ones are caused by the instruction being executed (`svc`, page fault, undefined instruction). `ELR` points at (or after) that instruction. Asynchronous ones (IRQ, FIQ, SError) come from outside, between instructions.

**Q: Why does `svc` return to the *next* instruction, but a page fault re-runs the faulting one?** For `svc`, `ELR` already holds the next PC. For an abort, `ELR` holds the faulting instruction so the kernel can fix the cause (e.g. map the page) and retry. That's how demand paging works.

**Q: Level- vs edge-triggered?** Level: the interrupt stays asserted while the device condition holds, so you must clear it at the device (the UART's `ICR`) or it fires again. Edge: one pulse per event; you can lose events if not careful.

**Q: What if you forget EOI?** The interrupt stays *active*: the GIC won't deliver it (or any lower-or-equal priority interrupt) to that core again. The timer seems to "stop".

**Q: Why 272 bytes, not 264?** 33 registers would be 264, which isn't a multiple of 16. We save 34 values (x0–x30, sp_el0, elr, spsr) = 272, which is aligned for free.

**Q: How would you measure interrupt latency?** Read `CNTPCT_EL0` in the handler and compare it with the programmed deadline (`CNTP_CVAL_EL0`).
