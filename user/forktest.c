// forktest: fork many children, check every exit status comes back.
#include "user.h"

int main(void)
{
    int n = 20, sum = 0;
    for (int i = 1; i <= n; i++) {
        int pid = fork();
        if (pid == 0)
            exit(i);
        if (pid < 0) { printf("forktest: fork %d failed\n", i); return 1; }
    }
    for (int i = 0; i < n; i++) {
        int st;
        if (wait(&st) < 0) { printf("forktest: wait failed\n"); return 1; }
        sum += st;
    }
    if (wait(0) != -1) { printf("forktest: extra child?\n"); return 1; }
    printf("forktest: %d children, exit statuses sum %d (expected %d): %s\n",
           n, sum, n * (n + 1) / 2, sum == n * (n + 1) / 2 ? "OK" : "FAIL");
    return 0;
}
