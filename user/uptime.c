#include "user.h"

int main(void)
{
    int t = uptime();
    printf("up %d.%02d seconds, %ld KB free\n", t / TICKS_PER_SEC, t % TICKS_PER_SEC,
           meminfo() / 1024);
    return 0;
}
