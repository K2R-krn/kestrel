// crash MODE: do something illegal. The kernel should kill only this
// process, print why, and keep running: fault isolation.
#include "user.h"

static int recurse(int n)
{
    volatile char pad[512];
    pad[0] = n;
    return recurse(n + 1) + pad[0];
}

static void usage(void)
{
    printf("usage: crash MODE\n"
           "  null    read address 0\n"
           "  kernel  read kernel memory (0x40100000)\n"
           "  device  read the UART registers directly\n"
           "  text    write to our own code (read-only page)\n"
           "  exec    jump into the stack (no-execute page)\n"
           "  stack   infinite recursion -> hits the stack guard page\n"
           "  undef   execute an undefined instruction\n"
           "  fp      use a floating-point register (FP is disabled)\n");
}

int main(int argc, char **argv)
{
    if (argc < 2) { usage(); return 1; }
    const char *m = argv[1];
    printf("crash: doing '%s'...\n", m);

    if (strcmp(m, "null") == 0)        return *(volatile int *)0;
    if (strcmp(m, "kernel") == 0)      return *(volatile int *)0x40100000UL;
    if (strcmp(m, "device") == 0)      return *(volatile int *)0x09000000UL;
    if (strcmp(m, "text") == 0)        { *(volatile int *)(uint64)main = 0; return 0; }
    if (strcmp(m, "exec") == 0) {
        volatile uint32 code[2] = { 0xd65f03c0, 0 };     // "ret", on the stack
        ((void (*)(void))(uint64)code)();
        return 0;
    }
    if (strcmp(m, "stack") == 0)       return recurse(0);
    if (strcmp(m, "undef") == 0)       { asm volatile("udf #0"); return 0; }
    if (strcmp(m, "fp") == 0)          { asm volatile(".inst 0x9e6703e0");  /* fmov d0, xzr */ return 0; }
    usage();
    return 1;
}
