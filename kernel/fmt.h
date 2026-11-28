#pragma once

typedef void (*fmt_out_fn)(char c, void *arg);
int vfmt(fmt_out_fn out, void *arg, const char *fmt, __builtin_va_list ap);
