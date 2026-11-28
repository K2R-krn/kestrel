#pragma once

#define NCPU        4               // CPUs QEMU starts with (-smp 4)
#define NPROC       64              // max processes; also bounds ASIDs (1..NPROC)
#define KSTACK_SIZE (16 * 1024)     // per-process kernel stack
#define HZ          100             // timer interrupts per second
#define MAXARG      16              // max exec arguments
#define MAXPATH     32              // max program-name length
