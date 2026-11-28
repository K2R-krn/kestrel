// usys.S: one tiny stub per system call.
// Number in x8, arguments already in x0-x5 (C calling convention), svc traps
// into the kernel, and the result comes back in x0.

#include "syscall.h"

.macro SYSCALL name, num
.global \name
\name:
    mov     x8, #\num
    svc     #0
    ret
.endm

SYSCALL fork,     SYS_fork
SYSCALL exit,     SYS_exit
SYSCALL wait,     SYS_wait
SYSCALL read,     SYS_read
SYSCALL write,    SYS_write
SYSCALL getpid,   SYS_getpid
SYSCALL exec,     SYS_exec
SYSCALL sleep,    SYS_sleep
SYSCALL uptime,   SYS_uptime
SYSCALL yield,    SYS_yield
SYSCALL sbrk,     SYS_sbrk
SYSCALL kill,     SYS_kill
SYSCALL ps,       SYS_ps
SYSCALL cpuid,    SYS_cpuid
SYSCALL shutdown, SYS_shutdown
SYSCALL meminfo,  SYS_meminfo
SYSCALL progs,    SYS_progs
SYSCALL ncpu,     SYS_ncpu
