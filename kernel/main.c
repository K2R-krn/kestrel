// main.c: kernel entry points. boot.S calls kmain() on CPU 0 and
// ksecondary() on every other CPU.

#include "types.h"
#include "arm.h"
#include "param.h"
#include "memlayout.h"
#include "spinlock.h"
#include "proc.h"
#include "defs.h"

extern char secondary_entry[];
extern char __kernel_start[], end[];

int ncpu_online = 1;

static void start_secondaries(void)
{
    for (int i = 1; i < NCPU; i++) {
        if (psci_cpu_on(i, (uint64)secondary_entry) != 0)
            continue;                     // fewer CPUs than NCPU (e.g. -smp 2)
        // Wait until it's up, so boot messages come out in order.
        while (!__atomic_load_n(&cpus[i].started, __ATOMIC_ACQUIRE))
            ;
        ncpu_online++;
    }
}

void kmain(void)
{
    uart_init();
    trap_init_cpu();          // exception vectors first: catch our own bugs
    kvm_init();               // build kernel page table...
    kvm_init_cpu();           // ...and turn the MMU and caches on
    kinit();                  // physical page allocator
    console_init();
    proc_init();
    gic_init();
    gic_init_cpu();
    timer_init_cpu();

    kprintf("\nKestrel: ARM64 kernel (%lu KB in memory at %p)\n",
            ((uint64)end - (uint64)__kernel_start) / 1024, __kernel_start);
    kprintf("cpu 0: online, timer %lu MHz, %lu MB free\n",
            timer_freq() / 1000000, kfree_count() * PGSIZE / (1024 * 1024));

    __atomic_store_n(&cpus[0].started, 1, __ATOMIC_RELEASE);
    start_secondaries();
    kprintf("%d CPUs online\n", ncpu_online);

    user_init();
    scheduler();
}

// Entered with the MMU off. Turn it on before touching shared data:
// atomic (exclusive) instructions are only guaranteed to work on cacheable memory.
void ksecondary(int id)
{
    kvm_init_cpu();
    trap_init_cpu();
    gic_init_cpu();
    timer_init_cpu();
    kprintf("cpu %d: online\n", id);
    __atomic_store_n(&cpus[id].started, 1, __ATOMIC_RELEASE);
    scheduler();
}
