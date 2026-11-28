// init: the first user process (pid 1). Starts the shell and restarts it if
// it exits. Also reaps orphaned processes, which the kernel re-parents to init.
#include "user.h"

int main(void)
{
    for (;;) {
        printf("init: starting sh\n");
        int pid = fork();
        if (pid < 0) {
            printf("init: fork failed\n");
            exit(1);
        }
        if (pid == 0) {
            char *argv[] = { "sh", 0 };
            exec("sh", argv);
            printf("init: exec sh failed\n");
            exit(1);
        }
        int wpid;
        while ((wpid = wait(0)) >= 0 && wpid != pid)
            ;   // an orphan: reaped, keep waiting for the shell
    }
}
