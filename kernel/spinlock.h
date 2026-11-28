#pragma once
#include "types.h"

struct cpu;

struct spinlock {
    volatile uint32 locked;   // 0 = free, 1 = held
    const char *name;         // for debugging
    struct cpu *cpu;          // which CPU holds it
};
