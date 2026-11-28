#pragma once

typedef unsigned char      uint8;
typedef unsigned short     uint16;
typedef unsigned int       uint32;
typedef unsigned long long uint64;
typedef signed long long   int64;
typedef uint64             pte_t;      // one page-table entry
typedef uint64            *pagetable_t; // 512 PTEs

#define NULL ((void *)0)
