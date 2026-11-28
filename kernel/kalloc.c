// kalloc.c: physical page allocator.
//
// Every free 4 KB page between the end of the kernel image and the end of RAM
// sits on a linked list, with the "next" pointer stored inside the free page
// itself, so tracking free memory costs no extra memory. kalloc pops a page;
// kfree pushes one. O(1) both ways.

#include "types.h"
#include "memlayout.h"
#include "spinlock.h"
#include "defs.h"

extern char end[];   // first address after the kernel image (kernel.ld)

struct run {
    struct run *next;
};

static struct {
    struct spinlock lock;
    struct run *freelist;
    uint64 nfree;
} kmem;

void kinit(void)
{
    initlock(&kmem.lock, "kmem");
    for (uint64 p = PGROUNDUP((uint64)end); p + PGSIZE <= RAM_END; p += PGSIZE)
        kfree((void *)p);
}

void kfree(void *pa)
{
    uint64 a = (uint64)pa;
    if (a % PGSIZE || a < (uint64)end || a >= RAM_END)
        panic("kfree: bad page %p", pa);

    // Fill with junk so a use-after-free shows up as garbage, not stale data.
    memset(pa, 0x01, PGSIZE);

    struct run *r = pa;
    acquire(&kmem.lock);
    r->next = kmem.freelist;
    kmem.freelist = r;
    kmem.nfree++;
    release(&kmem.lock);
}

// Returns a zeroed page, or 0 if memory is exhausted.
void *kalloc(void)
{
    acquire(&kmem.lock);
    struct run *r = kmem.freelist;
    if (r) {
        kmem.freelist = r->next;
        kmem.nfree--;
    }
    release(&kmem.lock);
    if (r)
        memset(r, 0, PGSIZE);
    return r;
}

uint64 kfree_count(void)
{
    acquire(&kmem.lock);
    uint64 n = kmem.nfree;
    release(&kmem.lock);
    return n;
}
