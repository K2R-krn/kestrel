#pragma once

// AArch64 translation-table descriptor bits (4 KB granule).
// See ARM ARM D8.3 "Translation table descriptor formats".

#define PTE_VALID     (1UL << 0)
#define PTE_TABLE     (3UL)          // L1/L2 entry pointing to a next-level table
#define PTE_BLOCK     (1UL)          // L1/L2 entry mapping a 1 GB / 2 MB block
#define PTE_PAGE      (3UL)          // L3 entry mapping a 4 KB page
#define PTE_TYPE_MASK (3UL)

#define PTE_ATTR(i)   ((uint64)(i) << 2)   // index into MAIR_EL1
#define MAIR_DEVICE   0                    // Device-nGnRnE: no caching/reordering
#define MAIR_NORMAL   1                    // Normal write-back cacheable

#define PTE_AP_EL0    (1UL << 6)     // AP[1]: user (EL0) may access
#define PTE_AP_RO     (1UL << 7)     // AP[2]: read-only
#define PTE_SH_INNER  (3UL << 8)     // inner shareable: coherent across CPUs
#define PTE_AF        (1UL << 10)    // access flag (unset -> fault on first use)
#define PTE_NG        (1UL << 11)    // not global: TLB entry tagged with ASID
#define PTE_PXN       (1UL << 53)    // EL1 may not execute
#define PTE_UXN       (1UL << 54)    // EL0 may not execute

#define PTE_ADDR(pte) ((pte) & 0x0000fffffffff000UL)

#define L1_SHIFT 30
#define L2_SHIFT 21
#define L3_SHIFT 12
#define PX(shift, va) (((uint64)(va) >> (shift)) & 0x1ff)
#define BLOCK_2M (1UL << L2_SHIFT)
