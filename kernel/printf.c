// printf.c: kernel printf and panic.

#include "types.h"
#include "arm.h"
#include "spinlock.h"
#include "fmt.h"
#include "defs.h"

volatile int panicked = 0;

// One lock so lines printed by different CPUs don't interleave.
struct spinlock printlock = { 0, "printf", 0 };

static void kputc(char c, void *arg)
{
    (void)arg;
    if (c == '\n')
        uart_putc('\r');
    uart_putc(c);
}

void kprintf(const char *fmt, ...)
{
    int locking = !panicked;          // after a panic, never block on the lock
    if (locking)
        acquire(&printlock);
    __builtin_va_list ap;
    __builtin_va_start(ap, fmt);
    vfmt(kputc, 0, fmt, ap);
    __builtin_va_end(ap);
    if (locking)
        release(&printlock);
}

void panic(const char *fmt, ...)
{
    intr_off();
    panicked = 1;                     // other CPUs' kprintf stop locking
    kprintf("\n*** KERNEL PANIC (cpu %d): ", cpuid());
    __builtin_va_list ap;
    __builtin_va_start(ap, fmt);
    vfmt(kputc, 0, fmt, ap);
    __builtin_va_end(ap);
    kprintf("\n");
    for (;;)
        wfi();
}
