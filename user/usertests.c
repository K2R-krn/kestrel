// usertests: automated tests of the kernel's guarantees.
// Tests that are supposed to crash run in a child process, and we check
// the kernel killed it (exit status -1) while everything else kept working.
// Run it from the shell, or via `make test`.

#include "user.h"

static int failures;

#define CHECK(cond, msg) do { if (!(cond)) { printf("    FAILED: %s\n", msg); return 0; } } while (0)

// Run fn in a child; return the child's exit status.
static int in_child(void (*fn)(void))
{
    int pid = fork();
    if (pid == 0) { fn(); exit(0); }
    int st = 12345;
    if (wait(&st) != pid)
        return 12345;
    return st;
}

// ---------- process basics ----------

static int t_exit_status(void)
{
    int pid = fork();
    if (pid == 0) exit(42);
    int st;
    CHECK(wait(&st) == pid, "wait returns the child's pid");
    CHECK(st == 42, "exit status reaches the parent");
    CHECK(wait(0) == -1, "wait with no children returns -1");
    return 1;
}

static int t_many_forks(void)
{
    for (int round = 0; round < 5; round++) {
        for (int i = 0; i < 10; i++) {
            int pid = fork();
            if (pid == 0) exit(i);
            CHECK(pid > 0, "fork");
        }
        int sum = 0, st;
        for (int i = 0; i < 10; i++) { CHECK(wait(&st) > 0, "wait"); sum += st; }
        CHECK(sum == 45, "all exit statuses collected");
    }
    return 1;
}

static int t_nproc_limit(void)
{
    int pids[80], n = 0;
    for (;;) {
        int pid = fork();
        if (pid == 0) { sleep(10000); exit(0); }
        if (pid < 0) break;
        pids[n++] = pid;
        CHECK(n < 80, "fork should fail once the process table is full");
    }
    CHECK(n > 40, "could create many processes");
    for (int i = 0; i < n; i++) kill(pids[i]);
    for (int i = 0; i < n; i++) CHECK(wait(0) > 0, "reap killed child");
    printf("    (created %d processes before fork failed)\n", n);
    return 1;
}

static int t_exec(void)
{
    int pid = fork();
    if (pid == 0) {
        char *argv[] = { "true", 0 };
        exec("true", argv);
        exit(99);
    }
    int st;
    wait(&st);
    CHECK(st == 0, "exec of a real program");
    char *argv[] = { "nosuchprogram", 0 };
    CHECK(exec("nosuchprogram", argv) == -1, "exec of a missing program fails and returns");
    for (int i = 0; i < 30; i++) {          // exec over and over: no leaks, no crashes
        pid = fork();
        if (pid == 0) { char *a[] = { "true", 0 }; exec("true", a); exit(99); }
        wait(&st);
        CHECK(st == 0, "repeated exec");
    }
    return 1;
}

static int t_kill(void)
{
    int pid = fork();
    if (pid == 0) { sleep(10000); exit(0); }
    sleep(5);
    CHECK(kill(pid) == 0, "kill a sleeping process");
    int st;
    CHECK(wait(&st) == pid && st == -1, "killed process exits with -1");
    CHECK(kill(99999) == -1, "kill of a missing pid fails");
    return 1;
}

// ---------- memory protection ----------

static void do_null(void)    { (void)*(volatile int *)0; }
static void do_kread(void)   { (void)*(volatile int *)0x40100000UL; }
static void do_kwrite(void)  { *(volatile int *)0x40200000UL = 1; }
static void do_device(void)  { (void)*(volatile int *)0x09000000UL; }
static void do_text(void)    { *(volatile int *)(uint64)do_text = 0; }
static void do_stackexec(void) {
    volatile uint32 code[2] = { 0xd65f03c0, 0 };
    ((void (*)(void))(uint64)code)();
}
static int recurse(int n) { volatile char pad[1024]; pad[0] = n; return recurse(n + 1) + pad[0]; }
static void do_overflow(void) { recurse(0); }
static void do_undef(void)    { asm volatile("udf #0"); }

static int t_protection(void)
{
    CHECK(in_child(do_null) == -1, "NULL dereference is killed");
    CHECK(in_child(do_kread) == -1, "reading kernel memory is killed");
    CHECK(in_child(do_kwrite) == -1, "writing kernel memory is killed");
    CHECK(in_child(do_device) == -1, "touching device registers is killed");
    CHECK(in_child(do_text) == -1, "writing to code (W^X) is killed");
    CHECK(in_child(do_stackexec) == -1, "executing the stack (NX) is killed");
    CHECK(in_child(do_overflow) == -1, "stack overflow hits the guard page");
    CHECK(in_child(do_undef) == -1, "undefined instruction is killed");
    return 1;
}

static int t_bad_syscall_args(void)
{
    CHECK(write(1, (void *)0x40100000UL, 10) == -1, "write() from a kernel address");
    CHECK(write(1, (void *)0, 10) == -1, "write() from NULL");
    CHECK(write(1, (void *)0x07000000UL, 10) == -1, "write() from unmapped memory");
    CHECK(exec((char *)0x40100000UL, 0) == -1, "exec() with a kernel pointer");
    int pid = fork();
    if (pid == 0) exit(0);
    sleep(2);
    CHECK(wait((int *)0x40100000UL) == -1, "wait() storing into kernel memory");
    CHECK(wait(0) == pid, "child still reapable afterwards");
    return 1;
}

static void do_after_shrink(void)
{
    char *p = sbrk(8192);
    p[0] = 1;
    sbrk(-8192);
    p[0] = 2;      // page is gone: must fault
}

static int t_sbrk(void)
{
    char *old = sbrk(0);
    char *p = sbrk(1 << 20);
    CHECK(p == old, "sbrk returns the old break");
    for (int i = 0; i < (1 << 20); i += 4096) p[i] = i;
    for (int i = 0; i < (1 << 20); i += 4096) CHECK(p[i] == (char)i, "heap pages hold data");
    CHECK(sbrk(-(1 << 20)) == p + (1 << 20), "sbrk shrink");
    CHECK(sbrk(0) == old, "break back to start");
    CHECK(sbrk(1L << 30) == (void *)-1, "sbrk past the stack is refused");
    CHECK(in_child(do_after_shrink) == -1, "freed heap page is unmapped");
    return 1;
}

static int t_fork_isolation(void)
{
    static volatile int shared = 7;
    char *heap = malloc(64);
    strcpy(heap, "parent");
    int pid = fork();
    if (pid == 0) {
        shared = 8;
        strcpy(heap, "child");
        exit(shared == 8 && strcmp(heap, "child") == 0 ? 0 : 1);
    }
    int st;
    wait(&st);
    CHECK(st == 0, "child sees its own writes");
    CHECK(shared == 7 && strcmp(heap, "parent") == 0, "parent unaffected by child writes");
    free(heap);
    return 1;
}

static int t_malloc(void)
{
    void *ptrs[300];
    for (int round = 0; round < 3; round++) {
        for (int i = 0; i < 300; i++) {
            ptrs[i] = malloc(1 + (i * 131) % 2048);
            CHECK(ptrs[i] != 0, "malloc");
            memset(ptrs[i], i, 1 + (i * 131) % 2048);
        }
        for (int i = 0; i < 300; i++) free(ptrs[i]);
    }
    return 1;
}

// ---------- scheduling ----------

static int t_sleep(void)
{
    int t0 = uptime();
    sleep(20);
    int dt = uptime() - t0;
    CHECK(dt >= 20 && dt < 40, "sleep(20) takes about 200 ms");
    return 1;
}

// More CPU-bound processes than CPUs. Without preemption, the extra ones
// couldn't start until the first ones finished. Each child reports how long
// it waited before it first got a CPU.
static int t_preemption(void)
{
    int n = 8, t0 = uptime();
    for (int i = 0; i < n; i++) {
        if (fork() == 0) {
            int started = uptime() - t0;
            int end = uptime() + 50;
            while (uptime() < end)
                ;
            exit(started);
        }
    }
    int worst = 0, st;
    for (int i = 0; i < n; i++) { wait(&st); if (st > worst) worst = st; }
    printf("    (8 spinners, slowest one waited %d ticks to first run)\n", worst);
    CHECK(worst < 30, "every process got CPU time quickly");
    return 1;
}

static int t_multicore(void)
{
    // Children spin and report the set of CPUs they ran on.
    int n = 4, t0 = uptime(), seen = 0, st;
    for (int i = 0; i < n; i++) {
        if (fork() == 0) {
            int mask = 0;
            while (uptime() < t0 + 40) mask |= 1 << cpuid();
            exit(mask);
        }
    }
    for (int i = 0; i < n; i++) { wait(&st); seen |= st; }
    int cpus = 0;
    for (int c = 0; c < 8; c++) if (seen & (1 << c)) cpus++;
    printf("    (work ran on %d of %d CPUs)\n", cpus, ncpu());
    CHECK(cpus == ncpu(), "processes ran on every CPU");
    return 1;
}

// ---------- runner ----------

struct test { const char *name; int (*fn)(void); };

static struct test tests[] = {
    { "exit status",          t_exit_status },
    { "many forks",           t_many_forks },
    { "process table limit",  t_nproc_limit },
    { "exec",                 t_exec },
    { "kill",                 t_kill },
    { "memory protection",    t_protection },
    { "bad syscall pointers", t_bad_syscall_args },
    { "sbrk",                 t_sbrk },
    { "fork isolation",       t_fork_isolation },
    { "malloc",               t_malloc },
    { "sleep",                t_sleep },
    { "preemption",           t_preemption },
    { "multicore",            t_multicore },
};

int main(void)
{
    int n = sizeof(tests) / sizeof(tests[0]);
    long mem0 = meminfo();
    printf("usertests: running %d tests (the kernel will print a few 'killed' lines: expected)\n", n);
    for (int i = 0; i < n; i++) {
        printf("  [%2d/%d] %s\n", i + 1, n, tests[i].name);
        // Run each test in its own process so its memory use is freed after.
        int pid = fork();
        if (pid == 0)
            exit(tests[i].fn() ? 0 : 1);
        int st;
        wait(&st);
        if (st != 0) {
            failures++;
            printf("  [%2d/%d] %s: FAILED (status %d)\n", i + 1, n, tests[i].name, st);
        }
    }
    long mem1 = meminfo();
    if (mem1 != mem0) {
        printf("  memory leak: %ld KB free before, %ld KB after\n", mem0 / 1024, mem1 / 1024);
        failures++;
    } else {
        printf("  no memory leaked (%ld KB free before and after)\n", mem1 / 1024);
    }
    if (failures == 0)
        printf("usertests: ALL %d TESTS PASSED\n", n);
    else
        printf("usertests: %d FAILED\n", failures);
    return failures != 0;
}
