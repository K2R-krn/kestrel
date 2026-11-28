// fmt.c: a small printf engine shared by the kernel and user programs.
// Supports %d %i %u %x %X %p %s %c %%, the 'l'/'ll' length modifiers,
// a field width, and the '0' and '-' flags (e.g. "%08lx", "%-10s").

#include "fmt.h"

static void out_padded(fmt_out_fn out, void *arg, const char *s, int len,
                       int width, int left, char pad, int *count)
{
    int fill = width > len ? width - len : 0;
    if (!left) {
        // Zero padding goes after a minus sign: -0042, not 00-42.
        if (pad == '0' && len > 0 && s[0] == '-') {
            out('-', arg); (*count)++; s++; len--;
        }
        while (fill-- > 0) { out(pad, arg); (*count)++; }
    }
    for (int i = 0; i < len; i++) { out(s[i], arg); (*count)++; }
    if (left)
        while (fill-- > 0) { out(' ', arg); (*count)++; }
}

static int utoa(unsigned long long v, int base, int upper, char *buf)
{
    const char *digits = upper ? "0123456789ABCDEF" : "0123456789abcdef";
    char tmp[24];
    int n = 0;
    do { tmp[n++] = digits[v % base]; v /= base; } while (v);
    for (int i = 0; i < n; i++) buf[i] = tmp[n - 1 - i];
    return n;
}

int vfmt(fmt_out_fn out, void *arg, const char *fmt, __builtin_va_list ap)
{
    int count = 0;
    char buf[32];

    for (; *fmt; fmt++) {
        if (*fmt != '%') { out(*fmt, arg); count++; continue; }
        fmt++;

        int left = 0, width = 0, lng = 0;
        char pad = ' ';
        for (;; fmt++) {
            if (*fmt == '-') left = 1;
            else if (*fmt == '0') pad = '0';
            else break;
        }
        while (*fmt >= '0' && *fmt <= '9') width = width * 10 + (*fmt++ - '0');
        while (*fmt == 'l') { lng++; fmt++; }

        int len = 0;
        switch (*fmt) {
        case 'd': case 'i': {
            long long v = lng ? __builtin_va_arg(ap, long long) : __builtin_va_arg(ap, int);
            if (v < 0) { buf[0] = '-'; len = 1 + utoa(-(unsigned long long)v, 10, 0, buf + 1); }
            else len = utoa(v, 10, 0, buf);
            out_padded(out, arg, buf, len, width, left, pad, &count);
            break;
        }
        case 'u': case 'x': case 'X': {
            unsigned long long v = lng ? __builtin_va_arg(ap, unsigned long long)
                                       : __builtin_va_arg(ap, unsigned int);
            len = utoa(v, *fmt == 'u' ? 10 : 16, *fmt == 'X', buf);
            out_padded(out, arg, buf, len, width, left, pad, &count);
            break;
        }
        case 'p': {
            unsigned long long v = (unsigned long long)__builtin_va_arg(ap, void *);
            buf[0] = '0'; buf[1] = 'x';
            len = 2 + utoa(v, 16, 0, buf + 2);
            out_padded(out, arg, buf, len, width, left, pad, &count);
            break;
        }
        case 's': {
            const char *s = __builtin_va_arg(ap, const char *);
            if (!s) s = "(null)";
            int n = 0;
            while (s[n]) n++;
            out_padded(out, arg, s, n, width, left, ' ', &count);
            break;
        }
        case 'c':
            buf[0] = (char)__builtin_va_arg(ap, int);
            out_padded(out, arg, buf, 1, width, left, ' ', &count);
            break;
        case '%':
            out('%', arg); count++;
            break;
        case 0:
            return count;
        default:                     // unknown: print it as-is so bugs are visible
            out('%', arg); out(*fmt, arg); count += 2;
        }
    }
    return count;
}
