# Phase 5: Multicore (SMP)

**Files:** `kernel/main.c`, `kernel/psci.c`, `kernel/spinlock.c`, `kernel/boot.S` (`secondary_entry`), `kernel/proc.c` (scheduler)

## Starting the other cores

CPU 0 finishes its own setup, then for each core calls PSCI `CPU_ON(target, entry = secondary_entry, context = id)`. PSCI is ARM's standard firmware interface; on QEMU, booted at EL1, it's reached with `hvc #0`, and real firmware (TF-A) uses `smc`. The new core starts at `secondary_entry` **with the MMU off**, `x0` = its id. It takes its own stack and enters `ksecondary()`, which:

1. **turns its MMU on first** with the same kernel page table (`kvm_init_cpu`),
2. installs the vector table, enables its GIC CPU interface and its timer,
3. sets `cpus[id].started` (a release store), and enters `scheduler()`.

CPU 0 waits for each `started` flag (an acquire load), so boot messages come out in order. If QEMU has fewer cores (`make run CPUS=2`), `CPU_ON` fails and that core is skipped.

**Why the MMU before anything else?** With the MMU off, all data accesses are Device/non-cacheable. The ARM architecture only guarantees exclusive load/store (the basis of our spinlocks) on Normal cacheable memory, and a non-coherent core would see stale data. So a secondary must not touch a lock until its MMU and caches are on.

## Per-CPU state

`struct cpu` holds the running process, the scheduler's saved context, and the interrupt-nesting counters. `mycpu()` indexes `cpus[]` by `MPIDR_EL1.Aff0`. It's only meaningful with interrupts off; otherwise the thread could be preempted and resumed on another core mid-function. (On real hardware with clusters, Aff1/Aff2 matter too; `TPIDR_EL1` is the usual place for a per-CPU pointer.)

## Spinlocks

```c
while (__atomic_exchange_n(&lk->locked, 1, __ATOMIC_ACQUIRE) != 0) ;   // acquire
__atomic_store_n(&lk->locked, 0, __ATOMIC_RELEASE);                    // release
```

On ARMv8.0 the exchange becomes a `ldaxr`/`stxr` loop: load-exclusive marks the address, and store-exclusive fails if another core wrote it in between. On ARMv8.1+ with LSE it's a single `swpa`. The release is a `stlr`.

**Why the ordering matters:** ARM is weakly ordered. Without acquire/release, the CPU could perform loads from inside the critical section *before* winning the lock, or make the unlock visible *before* its writes to the protected data. Acquire = nothing after it moves above it; release = nothing before it moves below it.

**Interrupts off while holding a lock** (`push_off`/`pop_off`, which nest): otherwise a core holding `tickslock` could take a timer interrupt whose handler spins on `tickslock` forever, deadlocked against itself.

## Locks in the kernel and their order

| Lock | Protects |
|---|---|
| `ptable.lock` | every process's state, parent, chan, killed: the whole scheduler |
| `tickslock` | the tick counter |
| `cons.lock` | the console input buffer |
| `kmem.lock` | the free page list |
| `printlock` | the UART output (so lines don't interleave) |

Order: `tickslock` / `cons.lock` → `ptable.lock` → `kmem.lock` / `printlock`. A lock may only be acquired while holding locks to its left, so no cycle (deadlock) is possible. `sleep()` is the one place we hold a lock across a context switch (`ptable.lock`), handed from the sleeping process to the scheduler and released on the other side.

## Scheduling across cores

All cores run the same `scheduler()` loop over one shared process table. A process can run on any core and migrate on each time slice (`spin` prints its migrations). Idle cores execute `wfi` until their next interrupt.

**Measured:** `usertests` shows 8 CPU-bound processes on 4 cores all start within ~4 ticks (preemption works), and that work lands on every core. `smptest` compares 1 worker against 4 workers each doing the same work. On a 2-core host QEMU gave 1.75×. Run it on your machine for the real number.

**Known limitation:** one lock and one table mean every core contends on every scheduling decision, and the linear scan always starts at slot 0 (low pids get favoured). The next step is per-CPU run queues with their own locks, plus work stealing when a queue is empty, which is roughly what Linux CFS does with its per-CPU runqueues and load balancing.

## Interview questions

**Q: What is a memory barrier, and which ones did you use?** An instruction that limits reordering. `dmb` orders memory accesses, `dsb` additionally waits for them (and TLB/cache maintenance) to complete, and `isb` flushes the pipeline so later instructions see new system-register state. Examples here: `dsb ishst` after a page-table write, `tlbi; dsb ish; isb` after unmapping, `isb` after writing `TTBR0`/`SCTLR`/`VBAR`. Locks use one-way acquire/release instead of full barriers.

**Q: Spinlock vs mutex (sleeping lock)?** Spinlock: busy-wait, very short critical sections, usable in interrupt handlers, interrupts must be off. Mutex: the waiter sleeps, so it's for long waits, but it can't be used in interrupt context. Our `sleep(chan, lk)` is the building block for one.

**Q: What's false sharing?** Two cores writing different variables in the same 64-byte cache line make the line bounce between their caches. Per-CPU data should be padded or aligned to cache lines.

**Q: How does a TLB invalidation reach other cores?** The `is` (inner shareable) form of `tlbi` is broadcast by the hardware to all cores in the inner shareable domain. `dsb ish` waits until all of them have completed it. On x86 the OS has to send IPIs instead ("TLB shootdown").

**Q: How would you deadlock this kernel?** Acquire locks out of order, e.g. take `tickslock` while holding `ptable.lock` while another core does the reverse. Or take any lock with interrupts on. `acquire()` panics if a core re-acquires a lock it already holds.

**Q: What would you change for 64+ cores?** Per-CPU run queues, per-CPU page-allocator caches, per-process locks instead of one table lock, and an ASID allocator with generations, because 8-bit ASIDs (256) would run out.
