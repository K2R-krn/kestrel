// spinlock.c: mutual exclusion between CPUs.
//
// acquire() spins on an atomic test-and-set. On AArch64 the compiler turns
// __atomic_exchange_n into a load-exclusive / store-exclusive loop
// (ldaxr/stxr), or a single swpa on CPUs with LSE atomics.
//
// Interrupts are turned off while a lock is held. Otherwise: CPU holds lock L,
// timer interrupt arrives, handler tries to take L, CPU spins on itself forever.

#include "types.h"
#include "arm.h"
#include "proc.h"
#include "defs.h"

void initlock(struct spinlock *lk, const char *name)
{
    lk->locked = 0;
    lk->name = name;
    lk->cpu = 0;
}

void acquire(struct spinlock *lk)
{
    push_off();
    if (holding(lk))
        panic("acquire: %s already held", lk->name);

    // ACQUIRE ordering: loads/stores after this can't move before it.
    while (__atomic_exchange_n(&lk->locked, 1, __ATOMIC_ACQUIRE) != 0)
        ;
    lk->cpu = mycpu();
}

void release(struct spinlock *lk)
{
    if (!holding(lk))
        panic("release: %s not held", lk->name);
    lk->cpu = 0;
    // RELEASE ordering: everything we wrote inside the critical section is
    // visible to the next CPU that acquires the lock (compiles to stlr).
    __atomic_store_n(&lk->locked, 0, __ATOMIC_RELEASE);
    pop_off();
}

// Must be called with interrupts off.
int holding(struct spinlock *lk)
{
    return lk->locked && lk->cpu == mycpu();
}

// push_off/pop_off are like intr_off/intr_on but they nest: two push_off()s
// need two pop_off()s, and interrupts come back on only if they were on before.
void push_off(void)
{
    int old = intr_get();
    intr_off();
    struct cpu *c = mycpu();
    if (c->noff == 0)
        c->intena = old;
    c->noff++;
}

void pop_off(void)
{
    struct cpu *c = mycpu();
    if (intr_get())
        panic("pop_off: interrupts on");
    if (c->noff < 1)
        panic("pop_off: unbalanced");
    c->noff--;
    if (c->noff == 0 && c->intena)
        intr_on();
}
