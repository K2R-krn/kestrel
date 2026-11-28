#pragma once
#include "types.h"

// The parts of the ELF64 format exec() needs.

#define ELF_MAGIC   0x464c457fU   // "\x7fELF", little-endian
#define ELFCLASS64  2
#define EM_AARCH64  183
#define ET_EXEC     2
#define PT_LOAD     1
#define PF_X        1
#define PF_W        2
#define PF_R        4

struct elfhdr {
    uint32 magic;
    uint8  ident[12];   // ident[0] = class, [1] = data (endianness), ...
    uint16 type;
    uint16 machine;
    uint32 version;
    uint64 entry;
    uint64 phoff;
    uint64 shoff;
    uint32 flags;
    uint16 ehsize;
    uint16 phentsize;
    uint16 phnum;
    uint16 shentsize;
    uint16 shnum;
    uint16 shstrndx;
};

struct proghdr {
    uint32 type;
    uint32 flags;
    uint64 off;
    uint64 vaddr;
    uint64 paddr;
    uint64 filesz;
    uint64 memsz;
    uint64 align;
};
