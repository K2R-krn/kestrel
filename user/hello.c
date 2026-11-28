// hello: prints its pid, CPU, and arguments.
#include "user.h"

int main(int argc, char **argv)
{
    printf("Hello from user space! pid %d, running on cpu %d\n", getpid(), cpuid());
    for (int i = 0; i < argc; i++)
        printf("  argv[%d] = \"%s\"\n", i, argv[i]);
    return 0;
}
