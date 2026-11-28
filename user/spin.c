// spin [seconds]: burn CPU, then report which CPUs the scheduler ran us on.
// Run a few with '&' to watch them spread across cores and get preempted.
#include "user.h"

int main(int argc, char **argv)
{
    int secs = argc > 1 ? atoi(argv[1]) : 3;
    int end = uptime() + secs * TICKS_PER_SEC;
    uint64 iters = 0;
    int seen = 0, moves = 0, last = -1;
    while (uptime() < end) {
        for (volatile int i = 0; i < 20000; i++)
            ;
        iters++;
        int c = cpuid();
        seen |= 1 << c;
        if (c != last) { moves++; last = c; }
    }
    printf("spin pid %d: %lu units of work, ran on cpus:", getpid(), iters);
    for (int c = 0; c < 8; c++)
        if (seen & (1 << c)) printf(" %d", c);
    printf(" (%d migrations)\n", moves - 1);
    return 0;
}
