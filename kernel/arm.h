#pragma once
#include "types.h"

// Helpers for AArch64 system registers and barriers.

#define read_sysreg(r) ({ uint64 __v; asm volatile("mrs %0, " #r : "=r"(__v)); __v; })
#define write_sysreg(r, v) asm volatile("msr " #r ", %0" ::"r"((uint64)(v)))

static inline void isb(void)     { asm volatile("isb" ::: "memory"); }
static inline void dsb_ish(void) { asm volatile("dsb ish" ::: "memory"); }
static inline void dsb_sy(void)  { asm volatile("dsb sy" ::: "memory"); }
static inline void wfi(void)     { asm volatile("wfi"); }

// DAIF.I (bit 7) masks IRQs. "daifclr #2" clears I, "daifset #2" sets it.
static inline void intr_on(void)  { asm volatile("msr daifclr, #2" ::: "memory"); }
static inline void intr_off(void) { asm volatile("msr daifset, #2" ::: "memory"); }
static inline int  intr_get(void) { return (read_sysreg(daif) & (1 << 7)) == 0; }

static inline int cpuid(void) { return read_sysreg(mpidr_el1) & 0xff; }

// Memory-mapped I/O. volatile stops the compiler caching or merging accesses.
static inline void   mmio_write32(uint64 a, uint32 v) { *(volatile uint32 *)a = v; }
static inline uint32 mmio_read32(uint64 a)            { return *(volatile uint32 *)a; }

// ESR_EL1 exception classes we care about (ESR[31:26]).
#define EC_UNKNOWN     0x00
#define EC_FP_ACCESS   0x07
#define EC_SVC64       0x15
#define EC_IABT_LOWER  0x20
#define EC_IABT_CUR    0x21
#define EC_PC_ALIGN    0x22
#define EC_DABT_LOWER  0x24
#define EC_DABT_CUR    0x25
#define EC_SP_ALIGN    0x26
#define EC_BRK         0x3c
