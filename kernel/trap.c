// trap.c: C side of exception handling (vectors.S calls in here).

#include "types.h"
#include "arm.h"
#include "param.h"
#include "memlayout.h"
#include "spinlock.h"
#include "proc.h"
#include "defs.h"

extern char vectors[];
extern void trapret(struct trapframe *tf) __attribute__((noreturn));

uint64 ticks;                  // timer ticks since boot (100 per second)
struct spinlock tickslock = { 0, "ticks", 0 };

void trap_init_cpu(void)
{
    write_sysreg(vbar_el1, (uint64)vectors);
    isb();
}

// Turn a data/instruction abort's fault-status code into words.
static const char *fault_kind(uint64 esr)
{
    uint64 fsc = esr & 0x3f;
    switch (fsc >> 2) {
    case 1: return "translation fault (address not mapped)";
    case 2: return "access-flag fault";
    case 3: return "permission fault";
    }
    if (fsc == 0x21) return "alignment fault";
    return "other fault";
}

static const char *ec_name(uint64 ec)
{
    switch (ec) {
    case EC_UNKNOWN:    return "unknown/undefined instruction";
    case EC_FP_ACCESS:  return "FP/SIMD use (disabled)";
    case EC_SVC64:      return "svc";
    case EC_IABT_LOWER: case EC_IABT_CUR: return "instruction abort";
    case EC_PC_ALIGN:   return "PC alignment";
    case EC_DABT_LOWER: case EC_DABT_CUR: return "data abort";
    case EC_SP_ALIGN:   return "SP alignment";
    case EC_BRK:        return "brk (breakpoint)";
    }
    return "?";
}

#define IRQ_NONE  0
#define IRQ_TIMER 1
#define IRQ_OTHER 2

static int handle_irq(void)
{
    uint32 iar = gic_ack();
    uint32 id = iar & 0x3ff;
    int kind = IRQ_OTHER;

    if (id >= 1020)                 // spurious: someone else took it, no EOI
        return IRQ_NONE;

    if (id == TIMER_IRQ) {
        timer_reload();
        if (cpuid() == 0) {         // one CPU keeps the global clock
            acquire(&tickslock);
            ticks++;
            wakeup(&ticks);
            release(&tickslock);
        }
        kind = IRQ_TIMER;
    } else if (id == UART0_IRQ) {
        uart_intr();
    } else {
        kprintf("unexpected interrupt %d on cpu %d\n", id, cpuid());
    }
    gic_eoi(iar);
    return kind;
}

// ---- From the kernel (EL1) ----

// The kernel itself faulted: a bug. Print everything we know and stop.
void kernel_trap(struct trapframe *tf)
{
    uint64 esr = read_sysreg(esr_el1), far = read_sysreg(far_el1);
    uint64 ec = esr >> 26;
    struct proc *p = myproc();
    panic("kernel exception: %s\n  ESR=%lx (EC=%lx%s%s) FAR=%lx ELR=%lx SPSR=%lx\n  "
          "x29(fp)=%lx x30(lr)=%lx  process=%s",
          ec_name(ec), esr, ec,
          (ec == EC_DABT_CUR || ec == EC_IABT_CUR) ? ", " : "",
          (ec == EC_DABT_CUR || ec == EC_IABT_CUR) ? fault_kind(esr) : "",
          far, tf->elr, tf->spsr, tf->x[29], tf->x[30], p ? p->name : "none");
}

// Interrupt while in the kernel. Only happens in scheduler()'s idle loop,
// since the kernel runs with interrupts masked everywhere else, so there is
// no process to preempt.
void kernel_irq(struct trapframe *tf)
{
    handle_irq();
}

void bad_vector(struct trapframe *tf, int which)
{
    panic("unexpected exception vector %d, ESR=%lx ELR=%lx",
          which, read_sysreg(esr_el1), tf->elr);
}

// ---- From user space (EL0) ----

// Synchronous exception from a user program: a syscall or a fault.
void user_trap(struct trapframe *tf)
{
    struct proc *p = myproc();
    uint64 esr = read_sysreg(esr_el1);
    uint64 ec = esr >> 26;

    if (ec == EC_SVC64) {
        if (killed(p))
            exit(-1);
        syscall();
    } else if (ec == EC_DABT_LOWER || ec == EC_IABT_LOWER) {
        kprintf("[kernel] pid %d (%s): %s on %s of %lx at pc %lx -> killed\n",
                p->pid, p->name, fault_kind(esr),
                ec == EC_IABT_LOWER ? "execute" : ((esr >> 6) & 1) ? "write" : "read",
                read_sysreg(far_el1), tf->elr);
        setkilled(p);
    } else {
        kprintf("[kernel] pid %d (%s): %s (ESR=%lx) at pc %lx -> killed\n",
                p->pid, p->name, ec_name(ec), esr, tf->elr);
        setkilled(p);
    }

    if (killed(p))
        exit(-1);
}

// Interrupt while a user program was running. A timer tick means its time
// slice is over: give the CPU to someone else (preemption).
void user_irq(struct trapframe *tf)
{
    struct proc *p = myproc();
    if (handle_irq() == IRQ_TIMER) {
        proc_tick();
        yield();
    }
    if (killed(p))
        exit(-1);
}

// A new process's first return to user space (via forkret).
void user_return(void)
{
    trapret(myproc()->tf);
}
