// timer.c: the ARM generic timer. Every CPU has its own EL1 physical timer
// (CNTP_*), which counts down TVAL ticks of CNTFRQ Hz and then raises PPI 30.
// We reload it every tick for HZ interrupts per second: that's the
// heartbeat that drives preemptive scheduling and sleep().

#include "types.h"
#include "arm.h"
#include "param.h"
#include "defs.h"

static uint64 interval;

uint64 timer_freq(void)
{
    return read_sysreg(cntfrq_el0);
}

void timer_reload(void)
{
    write_sysreg(cntp_tval_el0, interval);
}

void timer_init_cpu(void)
{
    interval = timer_freq() / HZ;
    timer_reload();
    write_sysreg(cntp_ctl_el0, 1);   // ENABLE=1, IMASK=0
    // CNTKCTL.EL0VCTEN: let user programs read the counter (for benchmarks)
    write_sysreg(cntkctl_el1, read_sysreg(cntkctl_el1) | (1 << 1));
    isb();
}
