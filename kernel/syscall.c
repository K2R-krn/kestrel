// syscall.c: system call dispatch and implementations.
//
// A user program does "mov x8, #N; svc #0". The CPU traps to el0_sync,
// which saves all registers in the trapframe and calls user_trap(), which
// calls syscall(). Arguments are read from the saved x0-x5; the return
// value is written to the saved x0, so the user sees it when we eret.
//
// User pointers are never dereferenced directly: they go through
// copyin/copyout, which walk the page table and fail cleanly on bad addresses.

#include "types.h"
#include "arm.h"
#include "param.h"
#include "memlayout.h"
#include "spinlock.h"
#include "proc.h"
#include "syscall.h"
#include "defs.h"

static uint64 arg(int n)
{
    return myproc()->tf->x[n];
}

static uint64 sys_fork(void)   { return fork(); }
static uint64 sys_exit(void)   { exit((int)arg(0)); }
static uint64 sys_wait(void)   { return wait(arg(0)); }
static uint64 sys_getpid(void) { return myproc()->pid; }
static uint64 sys_yield(void)  { yield(); return 0; }
static uint64 sys_sbrk(void)   { return growproc((int64)arg(0)); }
static uint64 sys_kill(void)   { return kill((int)arg(0)); }
static uint64 sys_ps(void)     { procdump(); return 0; }
static uint64 sys_cpuid(void)  { return cpuid(); }
static uint64 sys_meminfo(void){ return kfree_count() * PGSIZE; }
static uint64 sys_progs(void)  { list_programs(); return 0; }
static uint64 sys_ncpu(void)   { return ncpu_online; }

static uint64 sys_read(void)
{
    int fd = arg(0), n = arg(2);
    if (fd != 0 || n < 0)
        return -1;
    return console_read(arg(1), n);
}

static uint64 sys_write(void)
{
    int fd = arg(0), n = arg(2);
    if ((fd != 1 && fd != 2) || n < 0)
        return -1;
    return console_write(arg(1), n);
}

static uint64 sys_uptime(void)
{
    acquire(&tickslock);
    uint64 t = ticks;
    release(&tickslock);
    return t;
}

// sleep(n): block for n timer ticks (10 ms each).
static uint64 sys_sleep(void)
{
    uint64 n = arg(0);
    acquire(&tickslock);
    uint64 t0 = ticks;
    while (ticks - t0 < n) {
        if (killed(myproc())) {
            release(&tickslock);
            return -1;
        }
        sleep(&ticks, &tickslock);      // the timer interrupt wakes &ticks
    }
    release(&tickslock);
    return 0;
}

// exec(name, argv): copy the name and every argv string into the kernel
// first, because the user's memory is about to be thrown away.
static uint64 sys_exec(void)
{
    struct proc *p = myproc();
    char name[MAXPATH];
    char strs[MAXARG][64];
    char *argv[MAXARG + 1];

    if (copyinstr(p->pagetable, name, arg(0), sizeof(name)) < 0)
        return -1;
    uint64 uargv = arg(1);
    int i;
    for (i = 0; ; i++) {
        if (i >= MAXARG)
            return -1;
        uint64 ustr;
        if (copyin(p->pagetable, &ustr, uargv + i * sizeof(uint64), sizeof(ustr)) < 0)
            return -1;
        if (ustr == 0)
            break;
        if (copyinstr(p->pagetable, strs[i], ustr, sizeof(strs[i])) < 0)
            return -1;
        argv[i] = strs[i];
    }
    argv[i] = 0;
    return exec(p, name, argv);
}

static uint64 sys_shutdown(void)
{
    kprintf("[kernel] power off\n");
    psci_system_off();
}

static uint64 (*syscalls[])(void) = {
    [SYS_fork]     = sys_fork,
    [SYS_exit]     = sys_exit,
    [SYS_wait]     = sys_wait,
    [SYS_read]     = sys_read,
    [SYS_write]    = sys_write,
    [SYS_getpid]   = sys_getpid,
    [SYS_exec]     = sys_exec,
    [SYS_sleep]    = sys_sleep,
    [SYS_uptime]   = sys_uptime,
    [SYS_yield]    = sys_yield,
    [SYS_sbrk]     = sys_sbrk,
    [SYS_kill]     = sys_kill,
    [SYS_ps]       = sys_ps,
    [SYS_cpuid]    = sys_cpuid,
    [SYS_shutdown] = sys_shutdown,
    [SYS_meminfo]  = sys_meminfo,
    [SYS_progs]    = sys_progs,
    [SYS_ncpu]     = sys_ncpu,
};

void syscall(void)
{
    struct proc *p = myproc();
    uint64 num = p->tf->x[8];
    if (num > 0 && num < NELEM(syscalls) && syscalls[num]) {
        p->tf->x[0] = syscalls[num]();
    } else {
        kprintf("[kernel] pid %d (%s): unknown syscall %lu\n", p->pid, p->name, num);
        p->tf->x[0] = -1;
    }
}
