# Kestrel

A small Unix-like operating system kernel for **64-bit ARM (AArch64)**, written from scratch in C and assembly. It boots on QEMU's `virt` board with **4 CPU cores**, runs user programs in their own **virtual address spaces**, schedules them **preemptively across all cores**, and gives them a shell that works like bash: `fork()` → `exec()` → `wait()`.

```
Kestrel: ARM64 kernel (1492 KB in memory at 0x40100000)
cpu 0: online, timer 62 MHz, 125 MB free
cpu 1: online
cpu 2: online
cpu 3: online
4 CPUs online
init: starting sh

Welcome to Kestrel. Type 'help' to see the programs.
kestrel$ hello a b
Hello from user space! pid 3, running on cpu 0
  argv[0] = "hello"
  argv[1] = "a"
  argv[2] = "b"
kestrel$ crash null
crash: doing 'null'...
[kernel] pid 4 (crash): translation fault (address not mapped) on read of 0 at pc 4017f8 -> killed
[pid 4 exited with status -1]
kestrel$ spin 2 &
[5]
kestrel$ spin 2 &
[6]
kestrel$ ps
PID  PPID STATE   CPU  TICKS  MEM(KB) NAME
1    0    sleep   0    0      32      init
2    1    sleep   1    2      32      sh
5    2    run     3    78     32      spin
6    2    run     0    48     32      spin
7    2    run     1    0      32      ps
context switches per CPU: cpu0=71 cpu1=2 cpu2=35 cpu3=34
free memory: 128316 KB
kestrel$
spin pid 5: 20214 units of work, ran on cpus: 0 2 3 (4 migrations)
spin pid 6: 20623 units of work, ran on cpus: 0 1 2 (4 migrations)
```

## What's inside

| Area | What it does | Code |
|---|---|---|
| Boot | Parks extra cores, drops EL2→EL1 if needed, zeroes `.bss`, per-CPU stacks | `kernel/boot.S` |
| Exceptions | 16-entry vector table, full register save/restore (trapframe), decoded fault reports | `kernel/vectors.S`, `kernel/trap.c` |
| Interrupts | GICv2 distributor + CPU interface, per-core generic timer at 100 Hz, UART RX interrupts | `kernel/gic.c`, `kernel/timer.c`, `kernel/uart.c` |
| Physical memory | O(1) free-list page allocator, junk-fills freed pages to expose use-after-free | `kernel/kalloc.c` |
| Virtual memory | 3-level AArch64 page tables (39-bit VA, 4 KB pages), **ASID-tagged TLB** (no flush on context switch), **W^X kernel** (text read-only, data no-execute) | `kernel/vm.c`, `kernel/mmu.h` |
| Processes | fork / exec / exit / wait / kill, zombie reaping, orphan re-parenting to init | `kernel/proc.c` |
| Scheduling | Preemptive round-robin on every core, sleep/wakeup without lost wakeups | `kernel/proc.c`, `kernel/swtch.S` |
| SMP | Secondary cores started via **PSCI** firmware calls, spinlocks on ARM exclusive load/store with acquire/release ordering | `kernel/main.c`, `kernel/psci.c`, `kernel/spinlock.c` |
| Syscalls | 18 system calls via `svc #0` (Linux-style ABI: number in x8, args in x0–x5); every user pointer is validated by walking the page table | `kernel/syscall.c` |
| Program loading | ELF64 loader: one segment per permission (code R+X, data R+W), argv on the user stack | `kernel/exec.c` |
| Terminal | Line editing (backspace, Ctrl-U), Ctrl-D end-of-file, Ctrl-P process dump | `kernel/console.c` |
| User space | libc (printf, first-fit coalescing malloc), shell with background jobs, 17 programs | `user/` |

About 2,600 lines of kernel code (C, assembly, headers) and 1,000 lines of user code. Each phase is explained in [`docs/`](docs/).

## Quick start (macOS)

```sh
brew install llvm lld qemu
make run          # boot; quit QEMU with Ctrl-A then X
make test         # boot, run the automated test suite, power off
```

On Linux: `sudo apt install clang lld qemu-system-arm`, then the same commands.
Other targets: `make run CPUS=2`, `make debug` (waits for a debugger on port 1234), `make clean`.

Try these in the shell: `help`, `usertests`, `smptest`, `bench`, `spin 3 &` (a few times, then `ps`), `crash null`, `crash text`, `crash stack`, `forktest`, `memtest`. Press **Ctrl-P** at any time for the process table.

## Testing

`make test` boots the kernel, types `usertests` into the shell and checks the result. The suite has 13 tests and they all pass with 1, 2 and 4 CPUs:

- **Process lifecycle:** exit status reaches the parent, 50 fork/wait rounds, filling the process table until `fork()` fails cleanly, 30× repeated `exec`, `kill` of a sleeping process.
- **Memory protection (each case must be killed and nothing else affected):** NULL dereference, reading and writing kernel memory, touching device registers, writing to code (W^X), executing the stack (NX), stack overflow into the guard page, undefined instruction.
- **Hostile syscall arguments:** `write()` from kernel/NULL/unmapped addresses, `exec()` with a kernel pointer, `wait()` storing into kernel memory. All return -1 and the kernel survives.
- **Memory:** `sbrk` grow/shrink, a freed heap page really is unmapped, fork gives the child a private copy, malloc stress.
- **Scheduling:** `sleep()` timing, preemption (8 CPU-bound processes on 4 cores all get CPU time within a few ticks), work runs on every core.
- **No memory leaks:** free physical memory is identical before and after the whole suite.

## Measurements

Measured in QEMU (TCG emulation) on a 2-core Linux host. **Re-run `bench` and `smptest` on your own machine**: emulated timings depend on the host.

| | |
|---|---|
| syscall round trip (`getpid`) | ~2.9 µs |
| `fork` + `exit` + `wait` | ~1.3 ms |
| `fork` + `exec` + `exit` + `wait` | ~2.4 ms |
| `smptest` 4-worker throughput | 1.75× (the host had only 2 physical cores; expect close to 4× on 4+ cores) |
| Kernel ELF file | ~510 KB, including all 17 user programs (1.5 MB in memory with 1 MB of per-process kernel stacks) |

## Design decisions (and what I'd change)

- **Identity-mapped kernel in every address space (EL1-only), not a TTBR1 higher half.** User space is 0–128 MB, devices and RAM are mapped above it with kernel-only permissions. A user access to kernel memory takes a permission fault (tested). It's simpler to boot, because the kernel runs at the same address before and after the MMU is on. A TTBR1 higher-half kernel is the "real" design (Linux) and a planned upgrade.
- **ASIDs instead of TLB flushes.** Each process gets an 8-bit ASID (its slot number + 1). Its TLB entries are tagged with it, so a context switch is just a TTBR0 write. The TLB is flushed only for one ASID, when an address space is freed or replaced (`tlbi aside1is`, broadcast to all cores).
- **W^X everywhere.** Kernel `.text` is read-only and executable, everything else in the kernel is non-executable. User code pages are R+X, data and stack pages are R+W+NX. The ELF loader rejects any segment that asks for W+X.
- **One process-table lock.** It's simple and easy to reason about (no lock-ordering puzzles), but every scheduling decision on every core contends for it. Next step: per-CPU run queues with work stealing.
- **Interrupts off inside the kernel.** The kernel is non-preemptive: a timer tick only preempts user code. This removes a whole class of races. The cost is that a long syscall delays scheduling on that core.
- **Eager fork.** `fork()` copies every page. Copy-on-write would make fork+exec much cheaper and is the obvious next optimization.
- **No FP/SIMD in processes yet.** The kernel builds with `-mgeneral-regs-only`, and FP use in user mode traps and kills the process (`crash fp`). Supporting it means saving 32 128-bit registers per switch, ideally lazily.
- **Programs are embedded in the kernel image.** There's no disk or file system yet. `exec()` looks programs up in a table generated at build time.

## Roadmap

1. Per-CPU run queues and load balancing
2. Copy-on-write `fork()`
3. Higher-half kernel in TTBR1
4. virtio-blk driver + a simple file system, then pipes and `dup` for shell pipelines
5. **Run the EdgeRT int8 inference runtime on bare metal**: boot this kernel and run MobileNetV2 with no Linux underneath (EdgeRT's zero-heap-allocation design makes this practical)
6. Boot on real hardware (Raspberry Pi 4/5)

## Source map

```
kernel/
  boot.S       first instructions, EL2->EL1, stacks
  vectors.S    exception vector table, trapframe save/restore
  swtch.S      context switch (callee-saved registers + sp)
  main.c       boot sequence for CPU 0 and secondary CPUs
  trap.c       exception and interrupt handling
  vm.c         page tables, MMU, copyin/copyout, ASIDs
  kalloc.c     physical page allocator
  proc.c       processes, scheduler, sleep/wakeup, fork/exit/wait
  exec.c       ELF loader
  syscall.c    system call table and implementations
  console.c    terminal line discipline
  uart.c gic.c timer.c psci.c   device drivers / firmware calls
  spinlock.c printf.c string.c fmt.c   support code
user/
  sh.c init.c usertests.c bench.c smptest.c crash.c ...   programs
  ulib.c usys.S crt0.S user.ld   user-space runtime
docs/          one write-up per phase, with interview questions
```

## References

- *ARM Architecture Reference Manual for A-profile* (exceptions, MMU and TLB, barriers)
- ARM *GICv2 Architecture Specification*, *PSCI* specification, *PL011 TRM*
- MIT's xv6 (RISC-V), whose process and sleep/wakeup design this follows; all the ARM64-specific code (boot, vectors, MMU, GIC, timer, PSCI) is written for this project
- QEMU `hw/arm/virt.c` for the board's memory map
