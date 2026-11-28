// string.c: the handful of libc functions the kernel needs.
// The compiler may also emit calls to memset/memcpy for struct copies.

#include "types.h"
#include "defs.h"

void *memset(void *dst, int c, uint64 n)
{
    uint8 *d = dst;
    while (n--)
        *d++ = (uint8)c;
    return dst;
}

void *memmove(void *dst, const void *src, uint64 n)
{
    uint8 *d = dst;
    const uint8 *s = src;
    if (d == s || n == 0)
        return dst;
    if (d < s) {
        while (n--) *d++ = *s++;
    } else {                      // overlapping, copy backwards
        d += n; s += n;
        while (n--) *--d = *--s;
    }
    return dst;
}

void *memcpy(void *dst, const void *src, uint64 n)
{
    return memmove(dst, src, n);
}

int memcmp(const void *a, const void *b, uint64 n)
{
    const uint8 *x = a, *y = b;
    for (; n; n--, x++, y++)
        if (*x != *y)
            return *x - *y;
    return 0;
}

uint64 strlen(const char *s)
{
    uint64 n = 0;
    while (s[n])
        n++;
    return n;
}

int strcmp(const char *a, const char *b)
{
    while (*a && *a == *b)
        a++, b++;
    return (uint8)*a - (uint8)*b;
}

int strncmp(const char *a, const char *b, uint64 n)
{
    while (n && *a && *a == *b)
        n--, a++, b++;
    return n ? (uint8)*a - (uint8)*b : 0;
}

// Like strncpy but always NUL-terminates.
char *safestrcpy(char *dst, const char *src, int n)
{
    char *d = dst;
    if (n <= 0)
        return dst;
    while (--n > 0 && (*d = *src) != 0)
        d++, src++;
    *d = 0;
    return dst;
}
