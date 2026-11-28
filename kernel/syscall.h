#pragma once
// System call numbers, shared by the kernel and user/usys.S.
// Convention: number in x8, arguments in x0-x5, result in x0, then "svc #0".
// (The same convention as Linux on ARM64.)

#define SYS_fork      1
#define SYS_exit      2
#define SYS_wait      3
#define SYS_read      4
#define SYS_write     5
#define SYS_getpid    6
#define SYS_exec      7
#define SYS_sleep     8
#define SYS_uptime    9
#define SYS_yield    10
#define SYS_sbrk     11
#define SYS_kill     12
#define SYS_ps       13
#define SYS_cpuid    14
#define SYS_shutdown 15
#define SYS_meminfo  16
#define SYS_progs    17
#define SYS_ncpu     18
