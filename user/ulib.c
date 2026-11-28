// ulib.c: a minimal C library for user programs.

#include "user.h"
#include "fmt.h"

uint64 strlen(const char *s)
{
    uint64 n = 0;
    while (s[n]) n++;
    return n;
}

int strcmp(const char *a, const char *b)
{
    while (*a && *a == *b) a++, b++;
    return (uint8)*a - (uint8)*b;
}

char *strcpy(char *dst, const char *src)
{
    char *d = dst;
    while ((*d++ = *src++))
        ;
    return dst;
}

char *strchr(const char *s, int c)
{
    for (; *s; s++)
        if (*s == c)
            return (char *)s;
    return 0;
}

void *memset(void *dst, int c, uint64 n)
{
    uint8 *d = dst;
    while (n--) *d++ = c;
    return dst;
}

void *memmove(void *dst, const void *src, uint64 n)
{
    uint8 *d = dst;
    const uint8 *s = src;
    if (d < s) while (n--) *d++ = *s++;
    else { d += n; s += n; while (n--) *--d = *--s; }
    return dst;
}

void *memcpy(void *dst, const void *src, uint64 n) { return memmove(dst, src, n); }

int atoi(const char *s)
{
    int neg = 0, n = 0;
    if (*s == '-') neg = 1, s++;
    while (*s >= '0' && *s <= '9') n = n * 10 + (*s++ - '0');
    return neg ? -n : n;
}

// Read one line (keeps the '\n'). Returns buf; buf[0] == 0 on end-of-file.
char *gets(char *buf, int max)
{
    int i = 0;
    while (i + 1 < max) {
        char c;
        if (read(0, &c, 1) < 1)
            break;
        buf[i++] = c;
        if (c == '\n')
            break;
    }
    buf[i] = 0;
    return buf;
}

// ---- printf: format into a buffer, then one write() per call, so lines
// from different processes don't interleave mid-line. ----

struct pbuf { int fd; int n; char b[256]; };

static void pflush(struct pbuf *p)
{
    if (p->n) write(p->fd, p->b, p->n);
    p->n = 0;
}

static void pputc(char c, void *arg)
{
    struct pbuf *p = arg;
    p->b[p->n++] = c;
    if (p->n == sizeof(p->b))
        pflush(p);
}

static int vfprintf(int fd, const char *fmt, __builtin_va_list ap)
{
    struct pbuf p = { fd, 0, {0} };
    int n = vfmt(pputc, &p, fmt, ap);
    pflush(&p);
    return n;
}

int printf(const char *fmt, ...)
{
    __builtin_va_list ap;
    __builtin_va_start(ap, fmt);
    int n = vfprintf(1, fmt, ap);
    __builtin_va_end(ap);
    return n;
}

int fprintf(int fd, const char *fmt, ...)
{
    __builtin_va_list ap;
    __builtin_va_start(ap, fmt);
    int n = vfprintf(fd, fmt, ap);
    __builtin_va_end(ap);
    return n;
}

// ---- malloc: first-fit free list with block splitting and coalescing.
// Each block starts with a header holding its size; free blocks are kept in
// address order so neighbours can be merged on free(). ----

struct header {
    uint64 size;              // bytes in this block, header included
    struct header *next;      // next free block (only while free)
};

#define HDR   sizeof(struct header)
#define ALIGN(n) (((n) + 15) & ~15UL)

static struct header *freelist;

static struct header *morecore(uint64 need)
{
    uint64 n = need < 16384 ? 16384 : ALIGN(need);
    struct header *h = sbrk(n);
    if (h == (void *)-1)
        return 0;
    h->size = n;
    free((char *)h + HDR);
    return freelist;
}

void *malloc(uint64 n)
{
    if (n == 0)
        return 0;
    uint64 need = ALIGN(n + HDR);
    for (;;) {
        struct header **pp = &freelist;
        for (struct header *h = freelist; h; pp = &h->next, h = h->next) {
            if (h->size < need)
                continue;
            if (h->size - need >= HDR + 16) {       // split off the tail
                struct header *rest = (struct header *)((char *)h + need);
                rest->size = h->size - need;
                rest->next = h->next;
                *pp = rest;
                h->size = need;
            } else {
                *pp = h->next;
            }
            return (char *)h + HDR;
        }
        if (!morecore(need))
            return 0;
    }
}

void free(void *ptr)
{
    if (!ptr)
        return;
    struct header *b = (struct header *)((char *)ptr - HDR);
    struct header *prev = 0, *cur = freelist;
    while (cur && cur < b)
        prev = cur, cur = cur->next;
    b->next = cur;
    if (prev) prev->next = b; else freelist = b;
    if (cur && (char *)b + b->size == (char *)cur) {          // merge forward
        b->size += cur->size;
        b->next = cur->next;
    }
    if (prev && (char *)prev + prev->size == (char *)b) {     // merge backward
        prev->size += b->size;
        prev->next = b->next;
    }
}
