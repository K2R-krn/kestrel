#pragma once

// Physical memory map of QEMU's "virt" board (see hw/arm/virt.c in QEMU).
//
//   0x0800_0000  GICv2 distributor
//   0x0801_0000  GICv2 CPU interface
//   0x0900_0000  PL011 UART
//   0x4000_0000  RAM start (QEMU puts the device tree here)
//   0x4010_0000  our kernel image (see kernel.ld)
//   0x4800_0000  RAM end (we run QEMU with -m 128M)
//
// Virtual address layout (one TTBR0 table per process, 39-bit VA, 4 KB pages):
//
//   0x0000_0000 .. 0x0800_0000   user space (USER_TOP = 128 MB)
//   0x0800_0000 .. 0x0A00_0000   devices, EL1-only (same in every table)
//   0x4000_0000 .. 0x4800_0000   all RAM identity-mapped, EL1-only
//
// The kernel is identity-mapped (VA == PA) into every address space but with
// EL1-only permissions, the same split early Linux and xv6-x86 used. A user
// program that touches it takes a permission fault and is killed.

#define GICD_BASE   0x08000000UL
#define GICC_BASE   0x08010000UL
#define UART0_BASE  0x09000000UL

#define UART0_IRQ   33      // SPI 1  -> INTID 32 + 1
#define TIMER_IRQ   30      // PPI 14 -> INTID 16 + 14, EL1 physical timer

#define RAM_BASE    0x40000000UL
#define RAM_SIZE    (128UL * 1024 * 1024)
#define RAM_END     (RAM_BASE + RAM_SIZE)

#define USER_TOP    0x08000000UL           // first address above user space
#define USER_STACK_PAGES 4                  // 16 KB user stack
#define USER_STACK_TOP   USER_TOP           // stack grows down from here

#define PGSIZE      4096UL
#define PGSHIFT     12
#define PGROUNDUP(a)   (((a) + PGSIZE - 1) & ~(PGSIZE - 1))
#define PGROUNDDOWN(a) ((a) & ~(PGSIZE - 1))
