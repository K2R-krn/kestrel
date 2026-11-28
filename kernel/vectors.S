// vectors.S: the exception vector table and register save/restore.
//
// When an exception happens (syscall, fault, interrupt), the CPU:
//   1. saves PC in ELR_EL1 and PSTATE in SPSR_EL1, masks interrupts,
//   2. switches to EL1 and SP_EL1 (this process's kernel stack),
//   3. jumps to VBAR_EL1 + offset, where the offset says what happened.
//
// The table has 16 slots of 128 bytes: 4 sources x 4 kinds.
//   source: current EL using SP_EL0 | current EL using SP_ELx |
//           lower EL in AArch64     | lower EL in AArch32
//   kind:   synchronous | IRQ | FIQ | SError
// We only expect "current EL, SP_ELx" (kernel) and "lower EL, AArch64" (user).

// Push every general register plus the exception state: a struct trapframe.
.macro SAVE_REGS
    sub     sp, sp, #272
    stp     x0,  x1,  [sp, #16 * 0]
    stp     x2,  x3,  [sp, #16 * 1]
    stp     x4,  x5,  [sp, #16 * 2]
    stp     x6,  x7,  [sp, #16 * 3]
    stp     x8,  x9,  [sp, #16 * 4]
    stp     x10, x11, [sp, #16 * 5]
    stp     x12, x13, [sp, #16 * 6]
    stp     x14, x15, [sp, #16 * 7]
    stp     x16, x17, [sp, #16 * 8]
    stp     x18, x19, [sp, #16 * 9]
    stp     x20, x21, [sp, #16 * 10]
    stp     x22, x23, [sp, #16 * 11]
    stp     x24, x25, [sp, #16 * 12]
    stp     x26, x27, [sp, #16 * 13]
    stp     x28, x29, [sp, #16 * 14]
    mrs     x21, sp_el0
    mrs     x22, elr_el1
    mrs     x23, spsr_el1
    stp     x30, x21, [sp, #16 * 15]   // x30 @240, sp_el0 @248
    stp     x22, x23, [sp, #16 * 16]   // elr @256, spsr @264
.endm

// Reload everything from the trapframe at sp and return to where we came from.
.macro RESTORE_REGS_AND_ERET
    ldp     x22, x23, [sp, #16 * 16]
    msr     elr_el1, x22
    msr     spsr_el1, x23
    ldp     x30, x21, [sp, #16 * 15]
    msr     sp_el0, x21
    ldp     x0,  x1,  [sp, #16 * 0]
    ldp     x2,  x3,  [sp, #16 * 1]
    ldp     x4,  x5,  [sp, #16 * 2]
    ldp     x6,  x7,  [sp, #16 * 3]
    ldp     x8,  x9,  [sp, #16 * 4]
    ldp     x10, x11, [sp, #16 * 5]
    ldp     x12, x13, [sp, #16 * 6]
    ldp     x14, x15, [sp, #16 * 7]
    ldp     x16, x17, [sp, #16 * 8]
    ldp     x18, x19, [sp, #16 * 9]
    ldp     x20, x21, [sp, #16 * 10]
    ldp     x22, x23, [sp, #16 * 11]
    ldp     x24, x25, [sp, #16 * 12]
    ldp     x26, x27, [sp, #16 * 13]
    ldp     x28, x29, [sp, #16 * 14]
    add     sp, sp, #272
    eret
.endm

// One table slot: save registers, call a C handler with the trapframe.
.macro HANDLER label, cfunc, arg=0
\label:
    SAVE_REGS
    mov     x0, sp
    mov     x1, #\arg
    bl      \cfunc
    b       trap_return
.endm

.macro SLOT target
.balign 128
    b       \target
.endm

.text
.balign 2048                      // VBAR_EL1 needs 2 KB alignment
.global vectors
vectors:
    SLOT    bad_el1t_sync         // current EL, SP_EL0 (we never use this)
    SLOT    bad_el1t_irq
    SLOT    bad_el1t_fiq
    SLOT    bad_el1t_err
    SLOT    el1_sync              // current EL, SP_EL1: kernel
    SLOT    el1_irq
    SLOT    bad_el1h_fiq
    SLOT    bad_el1h_err
    SLOT    el0_sync              // lower EL, AArch64: user
    SLOT    el0_irq
    SLOT    bad_el0_fiq
    SLOT    bad_el0_err
    SLOT    bad_el0_32            // lower EL, AArch32: not supported
    SLOT    bad_el0_32
    SLOT    bad_el0_32
    SLOT    bad_el0_32

HANDLER el1_sync, kernel_trap
HANDLER el1_irq,  kernel_irq
HANDLER el0_sync, user_trap
HANDLER el0_irq,  user_irq

HANDLER bad_el1t_sync, bad_vector, 0
HANDLER bad_el1t_irq,  bad_vector, 1
HANDLER bad_el1t_fiq,  bad_vector, 2
HANDLER bad_el1t_err,  bad_vector, 3
HANDLER bad_el1h_fiq,  bad_vector, 4
HANDLER bad_el1h_err,  bad_vector, 5
HANDLER bad_el0_fiq,   bad_vector, 6
HANDLER bad_el0_err,   bad_vector, 7
HANDLER bad_el0_32,    bad_vector, 8

trap_return:
    RESTORE_REGS_AND_ERET

// trapret(tf): drop the kernel stack to tf and return to user mode with the
// registers in it. Used for a process's very first trip to user space.
.global trapret
trapret:
    mov     sp, x0
    RESTORE_REGS_AND_ERET
