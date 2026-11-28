// gic.c: ARM Generic Interrupt Controller v2.
//
// The distributor (GICD, one per system) decides which interrupts are enabled,
// their priority, and which CPU each one goes to. Each CPU has a CPU interface
// (GICC) where it acknowledges an interrupt (read IAR) and signals it's done
// (write EOIR).
//
// INTID ranges: 0-15 SGIs (CPU-to-CPU), 16-31 PPIs (private per CPU, e.g. its
// timer), 32+ SPIs (shared devices, e.g. the UART).

#include "types.h"
#include "arm.h"
#include "memlayout.h"
#include "defs.h"

#define GICD_CTLR       0x000
#define GICD_ISENABLER  0x100
#define GICD_IPRIORITYR 0x400
#define GICD_ITARGETSR  0x800
#define GICD_ICFGR      0xc00

#define GICC_CTLR 0x00
#define GICC_PMR  0x04
#define GICC_BPR  0x08
#define GICC_IAR  0x0c
#define GICC_EOIR 0x10

// Set an 8-bit field in a byte-indexed register bank (priority, target).
static void gicd_set_byte(uint64 bank, int id, uint8 v)
{
    uint64 a = GICD_BASE + bank + (id & ~3);
    int shift = (id & 3) * 8;
    uint32 r = mmio_read32(a);
    r = (r & ~(0xffu << shift)) | ((uint32)v << shift);
    mmio_write32(a, r);
}

static void gicd_enable(int id)
{
    // ISENABLER is write-1-to-set: writing 0 bits changes nothing.
    mmio_write32(GICD_BASE + GICD_ISENABLER + 4 * (id / 32), 1u << (id % 32));
}

// Once, on CPU 0: route the UART interrupt to CPU 0 and turn the GIC on.
void gic_init(void)
{
    mmio_write32(GICD_BASE + GICD_CTLR, 0);

    gicd_set_byte(GICD_IPRIORITYR, UART0_IRQ, 0xa0);
    gicd_set_byte(GICD_ITARGETSR, UART0_IRQ, 1 << 0);     // CPU 0
    // ICFGR: 2 bits per INTID, 0b00 = level-triggered (the PL011 is level).
    uint64 cfg = GICD_BASE + GICD_ICFGR + 4 * (UART0_IRQ / 16);
    mmio_write32(cfg, mmio_read32(cfg) & ~(3u << ((UART0_IRQ % 16) * 2)));
    gicd_enable(UART0_IRQ);

    mmio_write32(GICD_BASE + GICD_CTLR, 1);
}

// On every CPU: enable its private timer interrupt and its CPU interface.
void gic_init_cpu(void)
{
    // Registers for INTIDs 0-31 are banked: each CPU sees its own copy.
    gicd_set_byte(GICD_IPRIORITYR, TIMER_IRQ, 0xa0);
    gicd_enable(TIMER_IRQ);

    mmio_write32(GICC_BASE + GICC_PMR, 0xf0);    // accept priorities < 0xf0
    mmio_write32(GICC_BASE + GICC_BPR, 0);
    mmio_write32(GICC_BASE + GICC_CTLR, 1);
}

// Returns the raw IAR value; INTID = iar & 0x3ff (1023 = spurious).
uint32 gic_ack(void)
{
    return mmio_read32(GICC_BASE + GICC_IAR);
}

void gic_eoi(uint32 iar)
{
    mmio_write32(GICC_BASE + GICC_EOIR, iar);
}
