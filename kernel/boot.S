// boot.S: the first instructions every CPU runs.
//
// CPU 0 enters at _start (QEMU jumps to the ELF entry point).
// CPUs 1..3 stay powered off until kmain asks firmware (PSCI) to start them
// at secondary_entry, with their CPU id in x0.
//
// Both paths: make sure we're at EL1, give the CPU its own stack, call C.
// The MMU is still off here, so every address is physical.

#include "param.h"

.section .text.boot
.global _start
_start:
    mrs     x1, mpidr_el1
    and     x1, x1, #0xff           // Aff0 = core number
    cbz     x1, 1f
0:  wfe                             // not CPU 0: park forever
    b       0b

1:  bl      el2_to_el1

    // Zero .bss. C assumes globals start at 0 and the ELF doesn't store them.
    adrp    x1, __bss_start
    add     x1, x1, :lo12:__bss_start
    adrp    x2, __bss_end
    add     x2, x2, :lo12:__bss_end
2:  cmp     x1, x2
    b.hs    3f
    str     xzr, [x1], #8
    b       2b
3:  mov     x0, #0
    b       enter_c

.global secondary_entry
secondary_entry:                    // x0 = cpu id (PSCI context_id)
    mov     x19, x0
    bl      el2_to_el1
    mov     x0, x19

// x0 = cpu id. sp = boot_stacks + (id + 1) * KSTACK_SIZE
enter_c:
    adrp    x1, boot_stacks
    add     x1, x1, :lo12:boot_stacks
    mov     x2, #KSTACK_SIZE
    madd    x1, x2, x0, x1
    add     x1, x1, x2
    mov     sp, x1
    cbnz    x0, 1f
    bl      kmain                   // CPU 0
    b       hang
1:  bl      ksecondary              // CPUs 1..3
hang:
    wfe
    b       hang

// If firmware left us in EL2 (hypervisor level), drop to EL1 (kernel level).
// QEMU starts us in EL1 by default; real boards (e.g. Raspberry Pi) use EL2.
el2_to_el1:
    mrs     x9, CurrentEL
    lsr     x9, x9, #2
    cmp     x9, #2
    b.ne    1f
    mrs     x9, cnthctl_el2
    orr     x9, x9, #3              // let EL1 use the physical timer/counter
    msr     cnthctl_el2, x9
    msr     cntvoff_el2, xzr
    mov     x9, #(1 << 31)          // HCR_EL2.RW: EL1 runs AArch64
    msr     hcr_el2, x9
    mov     x9, #0x3c5              // SPSR: EL1h, all interrupts masked
    msr     spsr_el2, x9
    msr     elr_el2, x30            // "return" to our caller, but in EL1
    eret
1:  ret

.section .bss
.balign 16
.global boot_stacks
boot_stacks:
    .space  KSTACK_SIZE * NCPU      // one boot/scheduler stack per CPU
