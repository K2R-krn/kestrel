// memtest: malloc/free, sbrk, and fork's memory isolation.
#include "user.h"

int main(void)
{
    long before = meminfo();

    // 1. Allocate 200 blocks of different sizes, fill, verify, free.
    char *blocks[200];
    for (int i = 0; i < 200; i++) {
        uint64 sz = 16 + (i * 37) % 3000;
        blocks[i] = malloc(sz);
        if (!blocks[i]) { printf("memtest: malloc failed\n"); return 1; }
        memset(blocks[i], i & 0xff, sz);
    }
    for (int i = 0; i < 200; i++) {
        uint64 sz = 16 + (i * 37) % 3000;
        for (uint64 j = 0; j < sz; j++)
            if ((uint8)blocks[i][j] != (i & 0xff)) { printf("memtest: corrupted\n"); return 1; }
    }
    for (int i = 0; i < 200; i += 2) free(blocks[i]);
    for (int i = 1; i < 200; i += 2) free(blocks[i]);
    // After freeing everything, coalescing should let one big block fit.
    char *big = malloc(200 * 1024);
    printf("memtest: malloc/free of 200 blocks OK, big block after coalescing: %s\n",
           big ? "OK" : "FAIL");

    // 2. Fork isolation: the child's writes must not show up in the parent.
    volatile int *x = malloc(sizeof(int));
    *x = 1;
    int pid = fork();
    if (pid == 0) { *x = 2; exit(*x); }
    int st;
    wait(&st);
    printf("memtest: child saw %d, parent still sees %d: %s\n", st, *x,
           (st == 2 && *x == 1) ? "OK" : "FAIL");

    printf("memtest: process grew by %ld KB (heap), kernel free memory %ld -> %ld KB\n",
           (before - meminfo()) / 1024, before / 1024, meminfo() / 1024);
    return 0;
}
