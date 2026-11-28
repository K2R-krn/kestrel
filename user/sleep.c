// sleep N: sleep N seconds (the kernel counts 10 ms ticks).
#include "user.h"

int main(int argc, char **argv)
{
    int secs = argc > 1 ? atoi(argv[1]) : 1;
    sleep(secs * TICKS_PER_SEC);
    return 0;
}
