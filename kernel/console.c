// console.c: the terminal. Turns raw UART bytes into lines for read().
//
// The UART interrupt handler feeds characters in one at a time. We echo
// them, handle backspace and Ctrl-U (erase line), and only hand a line to
// read() once Enter is pressed, the same "canonical mode" a Unix tty uses.
// Ctrl-D is end-of-file. Ctrl-P prints the process table.

#include "types.h"
#include "param.h"
#include "spinlock.h"
#include "proc.h"
#include "defs.h"

#define INPUT_BUF 128
#define CTRL(x) ((x) - '@')
#define BACKSPACE 0x100

extern struct spinlock printlock;

static struct {
    struct spinlock lock;
    char buf[INPUT_BUF];
    uint32 r;   // read index
    uint32 w;   // write index: end of the last complete line
    uint32 e;   // edit index: where the next typed char goes
} cons;

static void echo(int c)
{
    if (c == BACKSPACE) {
        uart_putc('\b'); uart_putc(' '); uart_putc('\b');
    } else if (c == '\n') {
        uart_putc('\r'); uart_putc('\n');
    } else {
        uart_putc(c);
    }
}

void console_init(void)
{
    initlock(&cons.lock, "cons");
}

void console_intr(int c)
{
    int dump = 0;
    acquire(&cons.lock);
    switch (c) {
    case CTRL('P'):
        dump = 1;
        break;
    case CTRL('U'):
        while (cons.e != cons.w && cons.buf[(cons.e - 1) % INPUT_BUF] != '\n') {
            cons.e--;
            echo(BACKSPACE);
        }
        break;
    case 0x7f: case '\b':
        if (cons.e != cons.w) {
            cons.e--;
            echo(BACKSPACE);
        }
        break;
    default:
        if (c != 0 && cons.e - cons.r < INPUT_BUF) {
            if (c == '\r')
                c = '\n';
            if (c != CTRL('D'))
                echo(c);
            cons.buf[cons.e++ % INPUT_BUF] = c;
            if (c == '\n' || c == CTRL('D') || cons.e - cons.r == INPUT_BUF) {
                cons.w = cons.e;          // line complete: readers may have it
                wakeup(&cons.r);
            }
        }
    }
    release(&cons.lock);
    if (dump)
        procdump();
}

// read(0, dst, n): block until a full line is available.
int console_read(uint64 dst, int n)
{
    struct proc *p = myproc();
    int target = n;
    acquire(&cons.lock);
    while (n > 0) {
        while (cons.r == cons.w) {
            if (killed(p)) {
                release(&cons.lock);
                return -1;
            }
            sleep(&cons.r, &cons.lock);
        }
        int c = cons.buf[cons.r++ % INPUT_BUF];
        if (c == CTRL('D')) {
            if (n < target)
                cons.r--;   // keep EOF for next read, so that one returns 0
            break;
        }
        char ch = c;
        if (copyout(p->pagetable, dst, &ch, 1) < 0)
            break;
        dst++;
        n--;
        if (c == '\n')
            break;
    }
    release(&cons.lock);
    return target - n;
}

// write(1, src, n): copy from user memory in chunks and print.
int console_write(uint64 src, int n)
{
    struct proc *p = myproc();
    char buf[64];
    int done = 0;
    acquire(&printlock);                  // don't interleave with kprintf
    while (done < n) {
        int m = n - done > (int)sizeof(buf) ? (int)sizeof(buf) : n - done;
        if (copyin(p->pagetable, buf, src + done, m) < 0)
            break;
        for (int i = 0; i < m; i++) {
            if (buf[i] == '\n')
                uart_putc('\r');
            uart_putc(buf[i]);
        }
        done += m;
    }
    release(&printlock);
    return done == 0 && n > 0 ? -1 : done;
}
