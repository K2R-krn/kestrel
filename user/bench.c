// bench: measure the cost of basic kernel operations with the ARM generic
// counter (CNTVCT_EL0, readable from user mode). Under QEMU these are
// emulated timings, useful for comparing versions, not real-hardware numbers.
#include "user.h"

static inline uint64 now(void)
{
    uint64 v;
    asm volatile("isb; mrs %0, cntvct_el0" : "=r"(v));
    return v;
}

static inline uint64 freq(void)
{
    uint64 v;
    asm volatile("mrs %0, cntfrq_el0" : "=r"(v));
    return v;
}

static void report(const char *what, uint64 ticks, int n)
{
    uint64 ns = ticks * 1000000000UL / freq() / n;
    if (ns >= 10000)
        printf("  %-28s %6lu us\n", what, ns / 1000);
    else
        printf("  %-28s %6lu ns\n", what, ns);
}

int main(void)
{
    printf("bench: counter runs at %lu MHz\n", freq() / 1000000);

    int n = 20000;
    uint64 t = now();
    for (int i = 0; i < n; i++) getpid();
    report("syscall (getpid)", now() - t, n);

    n = 200;
    t = now();
    for (int i = 0; i < n; i++) {
        if (fork() == 0) exit(0);
        wait(0);
    }
    report("fork + exit + wait", now() - t, n);

    t = now();
    for (int i = 0; i < n; i++) {
        if (fork() == 0) { char *a[] = { "true", 0 }; exec("true", a); exit(1); }
        wait(0);
    }
    report("fork + exec + exit + wait", now() - t, n);

    n = 64;
    char *p = sbrk(n * 4096);
    t = now();
    for (int i = 0; i < n; i++) p[i * 4096] = 1;   // already mapped: no faults
    report("touch a heap page", now() - t, n);
    sbrk(-n * 4096);
    return 0;
}
