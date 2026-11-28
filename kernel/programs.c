// programs.c: look up user programs embedded in the kernel image.
// The table itself is generated at build time (scripts/gen_programs.sh).

#include "types.h"
#include "defs.h"

struct program {
    const char  *name;
    const uint8 *start;
    const uint8 *end;
};

extern const struct program programs[];

const uint8 *find_program(const char *name, uint64 *size)
{
    for (const struct program *p = programs; p->name; p++) {
        if (strcmp(p->name, name) == 0) {
            *size = p->end - p->start;
            return p->start;
        }
    }
    return 0;
}

void list_programs(void)
{
    for (const struct program *p = programs; p->name; p++)
        kprintf("  %-10s %5lu bytes\n", p->name, (uint64)(p->end - p->start));
}
