// proc.c: processes, the scheduler, sleep/wakeup, fork/exit/wait.

#include "types.h"
#include "arm.h"
#include "param.h"
#include "memlayout.h"
#include "spinlock.h"
#include "proc.h"
#include "defs.h"

struct cpu cpus[NCPU];

static struct {
    struct spinlock lock;
    struct proc proc[NPROC];
} ptable;

// Kernel stacks live in .bss: NPROC * 16 KB = 1 MB, fixed at link time.
static char kstacks[NPROC][KSTACK_SIZE] __attribute__((aligned(16)));

static int nextpid = 1;
static struct proc *initproc;

static void forkret(void);
static void wakeup_locked(void *chan);

void proc_init(void)
{
    initlock(&ptable.lock, "ptable");
}

// Interrupts must be off, or we could move to another CPU mid-function.
struct cpu *mycpu(void)
{
    return &cpus[cpuid()];
}

struct proc *myproc(void)
{
    push_off();
    struct proc *p = mycpu()->proc;
    pop_off();
    return p;
}

// Find an unused slot and set it up to run forkret() in the kernel.
static struct proc *allocproc(void)
{
    struct proc *p;
    acquire(&ptable.lock);
    for (p = ptable.proc; p < &ptable.proc[NPROC]; p++)
        if (p->state == UNUSED)
            goto found;
    release(&ptable.lock);
    return 0;

found:
    p->state = USED;          // claimed; the scheduler ignores USED slots
    p->pid = nextpid++;
    release(&ptable.lock);

    int slot = p - ptable.proc;
    p->asid = slot + 1;       // ASID 0 belongs to the kernel's own table
    p->killed = 0;
    p->xstate = 0;
    p->ticks = 0;
    p->cpu = -1;
    p->chan = 0;
    p->sz = p->heap_base = 0;
    p->kstack = kstacks[slot];
    p->tf = (struct trapframe *)(p->kstack + KSTACK_SIZE - sizeof(struct trapframe));
    memset(p->tf, 0, sizeof(*p->tf));

    p->pagetable = uvm_create();
    if (!p->pagetable) {
        acquire(&ptable.lock);
        p->state = UNUSED;
        release(&ptable.lock);
        return 0;
    }

    // First swtch() into this process "returns" into forkret, with the
    // stack pointer at its trapframe.
    memset(&p->context, 0, sizeof(p->context));
    p->context.lr = (uint64)forkret;
    p->context.sp = (uint64)p->tf;
    return p;
}

// Free a slot and everything it owns. Caller holds ptable.lock.
static void freeproc(struct proc *p)
{
    if (p->pagetable)
        uvm_free(p->pagetable, p->asid);
    p->pagetable = 0;
    p->sz = 0;
    p->pid = 0;
    p->parent = 0;
    p->name[0] = 0;
    p->chan = 0;
    p->killed = 0;
    p->xstate = 0;
    p->state = UNUSED;
}

// Create the first user process, running the "init" program.
void user_init(void)
{
    struct proc *p = allocproc();
    if (!p)
        panic("user_init: allocproc");
    char *argv[] = { "init", 0 };
    if (exec(p, "init", argv) < 0)
        panic("user_init: no init program");
    initproc = p;
    acquire(&ptable.lock);
    p->state = RUNNABLE;
    release(&ptable.lock);
}

// sbrk(): grow or shrink the heap by n bytes. Returns the old end, or -1.
uint64 growproc(int64 n)
{
    struct proc *p = myproc();
    uint64 sz = p->sz;
    uint64 limit = USER_STACK_TOP - (USER_STACK_PAGES + 1) * PGSIZE; // guard page
    if (n > 0) {
        if (sz + n > limit || sz + n < sz)
            return (uint64)-1;
        if (uvm_alloc(p->pagetable, sz, sz + n, PERM_R | PERM_W) == 0)
            return (uint64)-1;
    } else if (n < 0) {
        if (sz + n < p->heap_base)
            return (uint64)-1;
        uvm_dealloc(p->pagetable, sz, sz + n);
        tlb_flush_asid(p->asid);          // unmapped pages may be in the TLB
    }
    p->sz = sz + n;
    return sz;
}

// Duplicate the calling process. Parent gets the child's pid, child gets 0.
int fork(void)
{
    struct proc *p = myproc();
    struct proc *np = allocproc();
    if (!np)
        return -1;

    if (uvm_copy(p->pagetable, np->pagetable) < 0) {
        acquire(&ptable.lock);
        freeproc(np);
        release(&ptable.lock);
        return -1;
    }
    np->sz = p->sz;
    np->heap_base = p->heap_base;
    *np->tf = *p->tf;
    np->tf->x[0] = 0;                     // fork() returns 0 in the child
    safestrcpy(np->name, p->name, sizeof(np->name));

    int pid = np->pid;
    acquire(&ptable.lock);
    np->parent = p;
    np->state = RUNNABLE;
    release(&ptable.lock);
    return pid;
}

// Terminate the calling process. It stays a ZOMBIE until its parent wait()s.
void exit(int status)
{
    struct proc *p = myproc();
    if (p == initproc)
        panic("init exited");

    acquire(&ptable.lock);
    // Orphans are adopted by init, which reaps them.
    for (struct proc *c = ptable.proc; c < &ptable.proc[NPROC]; c++) {
        if (c->parent == p) {
            c->parent = initproc;
            if (c->state == ZOMBIE)
                wakeup_locked(initproc);
        }
    }
    wakeup_locked(p->parent);             // parent may be sleeping in wait()
    p->xstate = status;
    p->state = ZOMBIE;
    sched();
    panic("zombie exit");
}

// Wait for a child to exit; return its pid and store its exit status.
int wait(uint64 status_addr)
{
    struct proc *p = myproc();
    acquire(&ptable.lock);
    for (;;) {
        int havekids = 0;
        for (struct proc *c = ptable.proc; c < &ptable.proc[NPROC]; c++) {
            if (c->parent != p)
                continue;
            havekids = 1;
            if (c->state == ZOMBIE) {
                int pid = c->pid;
                if (status_addr &&
                    copyout(p->pagetable, status_addr, &c->xstate, sizeof(int)) < 0) {
                    release(&ptable.lock);
                    return -1;
                }
                freeproc(c);
                release(&ptable.lock);
                return pid;
            }
        }
        if (!havekids || p->killed) {
            release(&ptable.lock);
            return -1;
        }
        sleep(p, &ptable.lock);           // exit() wakes us via wakeup(parent)
    }
}

// Each CPU runs this forever after boot: pick a RUNNABLE process, switch to
// it, and get control back when it calls sched() (yield, sleep, or exit).
void scheduler(void)
{
    struct cpu *c = mycpu();
    c->proc = 0;
    for (;;) {
        // Interrupts on, so a device can wake someone if all are asleep.
        intr_on();

        int ran = 0;
        acquire(&ptable.lock);
        for (struct proc *p = ptable.proc; p < &ptable.proc[NPROC]; p++) {
            if (p->state != RUNNABLE)
                continue;
            p->state = RUNNING;
            p->cpu = cpuid();
            c->proc = p;
            c->nswitch++;
            switch_uvm(p);                // its address space (TTBR0 + ASID)
            swtch(&c->context, &p->context);
            // Back here once p gives up the CPU. Switch away from its page
            // table before dropping the lock: if p just exited, its parent
            // may free that table the moment the lock is released.
            switch_kvm();
            c->proc = 0;
            ran = 1;
        }
        release(&ptable.lock);
        if (!ran)
            wfi();                        // nothing to do: sleep until an interrupt
    }
}

// Give the CPU back to this CPU's scheduler. Caller holds only ptable.lock
// and has already changed p->state.
void sched(void)
{
    struct proc *p = myproc();
    if (!holding(&ptable.lock))  panic("sched: lock not held");
    if (mycpu()->noff != 1)      panic("sched: holding other locks");
    if (p->state == RUNNING)     panic("sched: still running");
    if (intr_get())              panic("sched: interrupts on");

    int intena = mycpu()->intena;  // belongs to this thread, not the CPU
    swtch(&p->context, &mycpu()->context);
    mycpu()->intena = intena;
}

void yield(void)
{
    struct proc *p = myproc();
    acquire(&ptable.lock);
    p->state = RUNNABLE;
    sched();
    release(&ptable.lock);
}

void proc_tick(void)
{
    struct proc *p = myproc();
    acquire(&ptable.lock);
    p->ticks++;
    release(&ptable.lock);
}

// A new process starts here, still holding ptable.lock from scheduler().
static void forkret(void)
{
    release(&ptable.lock);
    user_return();
}

// Atomically release lk and sleep on chan; reacquire lk when woken.
// Holding ptable.lock across the state change is what prevents a lost
// wakeup: wakeup() can't run between "decide to sleep" and "asleep".
void sleep(void *chan, struct spinlock *lk)
{
    struct proc *p = myproc();
    if (lk != &ptable.lock) {
        acquire(&ptable.lock);
        release(lk);
    }
    p->chan = chan;
    p->state = SLEEPING;
    sched();
    p->chan = 0;
    if (lk != &ptable.lock) {
        release(&ptable.lock);
        acquire(lk);
    }
}

static void wakeup_locked(void *chan)
{
    for (struct proc *p = ptable.proc; p < &ptable.proc[NPROC]; p++)
        if (p->state == SLEEPING && p->chan == chan)
            p->state = RUNNABLE;
}

void wakeup(void *chan)
{
    acquire(&ptable.lock);
    wakeup_locked(chan);
    release(&ptable.lock);
}

// Mark a process killed. It dies the next time it enters or leaves the kernel.
int kill(int pid)
{
    acquire(&ptable.lock);
    for (struct proc *p = ptable.proc; p < &ptable.proc[NPROC]; p++) {
        if (p->pid == pid && p->state != UNUSED && p->state != ZOMBIE) {
            p->killed = 1;
            if (p->state == SLEEPING)
                p->state = RUNNABLE;      // wake it so it notices
            release(&ptable.lock);
            return 0;
        }
    }
    release(&ptable.lock);
    return -1;
}

int killed(struct proc *p)
{
    acquire(&ptable.lock);
    int k = p->killed;
    release(&ptable.lock);
    return k;
}

void setkilled(struct proc *p)
{
    acquire(&ptable.lock);
    p->killed = 1;
    release(&ptable.lock);
}

// "ps": print the process table (also bound to Ctrl-P on the console).
void procdump(void)
{
    static const char *names[] = {
        [UNUSED] = "unused", [USED] = "new", [SLEEPING] = "sleep",
        [RUNNABLE] = "ready", [RUNNING] = "run", [ZOMBIE] = "zombie",
    };
    acquire(&ptable.lock);
    kprintf("PID  PPID STATE   CPU  TICKS  MEM(KB) NAME\n");
    for (struct proc *p = ptable.proc; p < &ptable.proc[NPROC]; p++) {
        if (p->state == UNUSED)
            continue;
        kprintf("%-4d %-4d %-7s ", p->pid, p->parent ? p->parent->pid : 0, names[p->state]);
        if (p->cpu >= 0) kprintf("%-4d", p->cpu); else kprintf("-   ");
        kprintf(" %-6lu %-7lu %s\n", p->ticks,
                p->pagetable ? uvm_pages(p->pagetable) * PGSIZE / 1024 : 0, p->name);
    }
    kprintf("context switches per CPU:");
    for (int i = 0; i < NCPU; i++)
        if (cpus[i].started)
            kprintf(" cpu%d=%lu", i, cpus[i].nswitch);
    kprintf("\nfree memory: %lu KB\n", kfree_count() * PGSIZE / 1024);
    release(&ptable.lock);
}
