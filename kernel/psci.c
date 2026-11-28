// psci.c: Power State Coordination Interface, ARM's standard firmware API
// for starting/stopping CPUs. On QEMU virt (booted at EL1) the "firmware" is
// QEMU itself, reached with the HVC (hypervisor call) instruction.

#include "types.h"
#include "defs.h"

#define PSCI_CPU_ON     0xC4000003UL   // SMC64 calling convention
#define PSCI_SYSTEM_OFF 0x84000008UL

static int64 psci_call(uint64 fn, uint64 a1, uint64 a2, uint64 a3)
{
    register uint64 x0 asm("x0") = fn;
    register uint64 x1 asm("x1") = a1;
    register uint64 x2 asm("x2") = a2;
    register uint64 x3 asm("x3") = a3;
    asm volatile("hvc #0" : "+r"(x0) : "r"(x1), "r"(x2), "r"(x3) : "memory");
    return (int64)x0;
}

// Start CPU `cpu` at physical address `entry`, with x0 = cpu.
// Returns 0 on success, a negative PSCI error otherwise (e.g. no such CPU).
int psci_cpu_on(int cpu, uint64 entry)
{
    return (int)psci_call(PSCI_CPU_ON, cpu, entry, cpu);
}

void psci_system_off(void)
{
    psci_call(PSCI_SYSTEM_OFF, 0, 0, 0);
    panic("psci: SYSTEM_OFF returned");
}
