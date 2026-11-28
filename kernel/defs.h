#pragma once
#include "types.h"

struct spinlock;
struct proc;
struct cpu;
struct trapframe;
struct context;

// uart.c
void   uart_init(void);
void   uart_putc(char c);
int    uart_getc(void);          // -1 if nothing waiting
void   uart_intr(void);

// console.c
void   console_init(void);
void   console_intr(int c);
int    console_read(uint64 dst, int n);
int    console_write(uint64 src, int n);

// printf.c
void   kprintf(const char *fmt, ...);
void   panic(const char *fmt, ...) __attribute__((noreturn));
extern volatile int panicked;

// string.c
void  *memset(void *dst, int c, uint64 n);
void  *memcpy(void *dst, const void *src, uint64 n);
void  *memmove(void *dst, const void *src, uint64 n);
int    memcmp(const void *a, const void *b, uint64 n);
uint64 strlen(const char *s);
int    strcmp(const char *a, const char *b);
int    strncmp(const char *a, const char *b, uint64 n);
char  *safestrcpy(char *dst, const char *src, int n);

// spinlock.c
void   initlock(struct spinlock *lk, const char *name);
void   acquire(struct spinlock *lk);
void   release(struct spinlock *lk);
int    holding(struct spinlock *lk);
void   push_off(void);
void   pop_off(void);

// trap.c
void   trap_init_cpu(void);
void   user_return(void) __attribute__((noreturn));
extern uint64 ticks;
extern struct spinlock tickslock;

// gic.c
void   gic_init(void);
void   gic_init_cpu(void);
uint32 gic_ack(void);
void   gic_eoi(uint32 iar);

// timer.c
void   timer_init_cpu(void);
void   timer_reload(void);
uint64 timer_freq(void);

// kalloc.c
void   kinit(void);
void  *kalloc(void);
void   kfree(void *pa);
uint64 kfree_count(void);

// vm.c
void        kvm_init(void);
void        kvm_init_cpu(void);
pagetable_t uvm_create(void);
void        uvm_free(pagetable_t pt, uint64 asid);
int         uvm_map(pagetable_t pt, uint64 va, uint64 pa, int perm);
uint64      uvm_alloc(pagetable_t pt, uint64 oldsz, uint64 newsz, int perm);
uint64      uvm_dealloc(pagetable_t pt, uint64 oldsz, uint64 newsz);
int         uvm_copy(pagetable_t from, pagetable_t to);
uint64      walkaddr(pagetable_t pt, uint64 va);
uint64      uvm_pages(pagetable_t pt);
int         copyout(pagetable_t pt, uint64 dstva, const void *src, uint64 len);
int         copyin(pagetable_t pt, void *dst, uint64 srcva, uint64 len);
int         copyinstr(pagetable_t pt, char *dst, uint64 srcva, uint64 max);
void        switch_uvm(struct proc *p);
void        switch_kvm(void);
void        tlb_flush_asid(uint64 asid);
#define PERM_R 1
#define PERM_W 2
#define PERM_X 4

// proc.c
struct cpu  *mycpu(void);
struct proc *myproc(void);
void   proc_init(void);
void   user_init(void);
void   scheduler(void) __attribute__((noreturn));
void   sched(void);
void   yield(void);
void   sleep(void *chan, struct spinlock *lk);
void   wakeup(void *chan);
int    fork(void);
void   exit(int status) __attribute__((noreturn));
int    wait(uint64 status_addr);
int    kill(int pid);
int    killed(struct proc *p);
void   setkilled(struct proc *p);
void   procdump(void);
uint64 growproc(int64 n);
void   proc_tick(void);

// swtch.S
void   swtch(struct context *old, struct context *new);

// exec.c
int    exec(struct proc *p, const char *name, char **argv);

// programs.c (user binaries linked into the kernel image)
const uint8 *find_program(const char *name, uint64 *size);
void         list_programs(void);

// syscall.c
void   syscall(void);

// main.c
extern int ncpu_online;

// psci.c
int    psci_cpu_on(int cpu, uint64 entry);
void   psci_system_off(void) __attribute__((noreturn));

#define NELEM(a) (sizeof(a) / sizeof((a)[0]))
