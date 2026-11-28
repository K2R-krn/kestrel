# Phase 1: Boot, UART, printf

**Files:** `kernel/boot.S`, `kernel/kernel.ld`, `kernel/uart.c`, `kernel/printf.c`, `kernel/fmt.c`, `kernel/psci.c`, `Makefile`

## What happens at power-on

1. QEMU loads `build/kernel.elf` at the addresses in its program headers (`0x40100000`, set by `kernel.ld`) and jumps to the ELF entry point, `_start`.
2. Only CPU 0 runs. QEMU emulates PSCI firmware, which keeps CPUs 1–3 powered off until someone asks for them (phase 5).
3. `_start` reads `MPIDR_EL1` (the "who am I" register: bits 7:0 are the core number). If it isn't core 0, it parks in a `wfe` loop. That's a safety net for boards that start every core at once (e.g. Raspberry Pi).
4. `el2_to_el1`: if firmware started us in EL2 (hypervisor level), configure `HCR_EL2.RW` (EL1 is 64-bit), let EL1 use the timer (`CNTHCTL_EL2`), set `SPSR_EL2` to "EL1, interrupts masked", put the return address in `ELR_EL2` and `eret`. QEMU starts us in EL1 already; real boards often use EL2.
5. Zero `.bss`. C assumes uninitialised globals are 0, but the ELF file doesn't store them, so the loader doesn't either.
6. Set `sp` to this CPU's boot stack (`boot_stacks + (id+1)*16KB`; stacks grow down) and call `kmain()`.

## Exception levels in one paragraph

AArch64 has four privilege levels. **EL0** runs user programs, **EL1** the OS kernel, **EL2** a hypervisor, **EL3** secure firmware. You can only move *up* by taking an exception (a syscall `svc`, a fault, an interrupt) and only *down* with `eret`, which restores the saved PC (`ELR_ELx`) and PSTATE (`SPSR_ELx`). Each level has its own stack pointer (`SP_EL0`, `SP_EL1`, …), which is why the kernel gets a fresh stack on every syscall without user code being able to corrupt it.

## The linker script

`kernel.ld` decides the physical layout: `.text` (code, with `.text.boot` forced first so `_start` is at the entry address), `.rodata`, `.data`, `.bss`. Each boundary is page-aligned and exported as a symbol (`etext`, `erodata`, `end`), because phase 3 uses them to give each region different page permissions. `end` is where the page allocator starts.

## UART (PL011)

QEMU's serial port is an ARM PL011 at `0x09000000`. Output is polled: wait while the "transmit FIFO full" flag (`FR` bit 5) is set, then write the byte to `DR`. All device registers are accessed through `volatile` pointers so the compiler doesn't cache, merge or drop accesses. Input becomes interrupt-driven in phase 2.

## printf

`fmt.c` is a small formatter (`%d %u %x %p %s %c`, `l`/`ll`, width, `0` and `-` flags). The kernel and user space share it. Kernel `kprintf` takes a spinlock so lines from different CPUs don't interleave; `panic()` sets a flag first so a crashing CPU never waits on that lock.

## Compiler flags that matter

| Flag | Why |
|---|---|
| `--target=aarch64-none-elf -ffreestanding -nostdlib -nostdinc` | Bare metal: no OS, no libc, no system headers |
| `-mgeneral-regs-only` | Never use FP/SIMD registers. The kernel doesn't save them on a context switch, and an FP instruction with FP disabled traps. Linux builds its kernel the same way |
| `-mstrict-align` | Before the MMU is on, all memory is treated as Device memory, where unaligned accesses fault |
| `-fno-builtin` | Stops the compiler turning our `memset` loop into a call to `memset` (infinite recursion) |
| `-std=gnu11` | Needed for the `asm` keyword |

## Interview questions

**Q: What does the CPU do between reset and your first instruction?** It starts in the highest implemented EL with the MMU and caches off. Firmware (here QEMU) loads the image and jumps to its entry point. Every address is physical until we turn the MMU on.

**Q: Why zero `.bss` in assembly, not C?** C code may read a global before we could zero it, and the stack itself could be in `.bss` (ours is). The zeroing loop uses only registers.

**Q: How do multiple cores boot?** Either all start at once at the same address (they must check `MPIDR` and park), or the primary starts them explicitly through firmware. On ARM servers and QEMU that's PSCI `CPU_ON`; spin-tables are an older approach.

**Q: What is `volatile` for in a driver?** It tells the compiler every access has a side effect and must happen exactly as written, in order. It does *not* order accesses between CPUs or against the hardware's own buffering; that's what barriers (`dsb`, `dmb`) and the Device memory type are for.

**Q: How does `eret` from EL2 to EL1 work?** `eret` loads PC from `ELR_EL2` and PSTATE from `SPSR_EL2`. Writing `SPSR_EL2 = 0x3c5` means "mode EL1h (EL1 using SP_EL1), DAIF all masked", so we land at EL1 with interrupts off.
