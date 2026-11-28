#pragma once
#include "types.h"
#include "param.h"
#include "spinlock.h"

// Callee-saved registers, saved by swtch() when a thread gives up the CPU.
// The caller-saved ones (x0-x18) were already saved by the C compiler at the
// call site, so this is all a context switch needs.
struct context {
    uint64 x19, x20, x21, x22, x23, x24, x25, x26, x27, x28;
    uint64 fp;   // x29
    uint64 lr;   // x30: where swtch() "returns" to
    uint64 sp;
};

// Registers saved on the kernel stack on every exception (vectors.S).
// Layout must match the offsets in vectors.S. 272 bytes = 17 * 16, which
// keeps sp 16-byte aligned as AArch64 requires.
struct trapframe {
    uint64 x[31];    // x0..x30          offset 0
    uint64 sp_el0;   // user stack ptr   offset 248
    uint64 elr;      // return PC        offset 256
    uint64 spsr;     // saved PSTATE     offset 264
};

struct cpu {
    struct proc *proc;        // process running here, or 0
    struct context context;   // swtch() here to enter scheduler()
    int noff;                 // depth of push_off() nesting
    int intena;               // were interrupts on before push_off()?
    volatile int started;
    uint64 nswitch;           // context switches done on this CPU (for ps)
};

enum procstate { UNUSED, USED, SLEEPING, RUNNABLE, RUNNING, ZOMBIE };

struct proc {
    // All fields below are protected by ptable.lock (one lock, like early xv6:
    // simple and obviously correct; a per-process lock would scale better).
    enum procstate state;
    void *chan;               // sleeping on this
    int killed;
    int xstate;               // exit status for wait()
    int pid;
    struct proc *parent;
    int cpu;                  // last CPU it ran on (for ps)
    uint64 ticks;             // timer ticks it has run for

    // Private to the process (only touched by itself, or before it runs).
    pagetable_t pagetable;    // user address space (L1 table)
    uint64 asid;              // address-space ID: tags its TLB entries
    uint64 sz;                // end of heap (sbrk)
    uint64 heap_base;
    char *kstack;             // bottom of kernel stack
    struct trapframe *tf;     // saved user registers, at top of kstack
    struct context context;   // swtch() here to run the process
    char name[16];
};

extern struct cpu cpus[NCPU];
