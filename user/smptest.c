// smptest [N]: measure multi-core speedup.
// Times 1 worker doing a fixed amount of work, then N workers each doing the
// same amount at once. If N cores really run in parallel, the second run
// takes about as long as the first: throughput speedup close to N.
#include "user.h"

static void work(uint64 units)
{
    for (uint64 u = 0; u < units; u++)
        for (volatile int i = 0; i < 20000; i++)
            ;
}

static int run(int n, uint64 units)
{
    int t0 = uptime();
    for (int i = 0; i < n; i++) {
        int pid = fork();
        if (pid == 0) { work(units); exit(0); }
        if (pid < 0) { printf("smptest: fork failed\n"); exit(1); }
    }
    for (int i = 0; i < n; i++)
        wait(0);
    return uptime() - t0;
}

int main(int argc, char **argv)
{
    int n = argc > 1 ? atoi(argv[1]) : 4;

    // Calibrate: how many units fit in about one second on one core?
    uint64 units = 0;
    int t0 = uptime();
    while (uptime() - t0 < TICKS_PER_SEC) { work(1); units++; }

    int t1 = run(1, units);
    int tn = run(n, units);
    if (t1 < 1) t1 = 1;
    if (tn < 1) tn = 1;
    int x100 = (n * t1 * 100) / tn;
    printf("smptest: 1 worker  %d.%02ds\n", t1 / 100, t1 % 100);
    printf("smptest: %d workers %d.%02ds (each doing the same work)\n", n, tn / 100, tn % 100);
    printf("smptest: throughput speedup %d.%02dx on %d workers\n", x100 / 100, x100 % 100, n);
    return 0;
}
