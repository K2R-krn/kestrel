#pragma once

typedef unsigned long  uint64;
typedef unsigned int   uint32;
typedef unsigned char  uint8;
#define NULL ((void *)0)

// System calls (user/usys.S)
int    fork(void);
void   exit(int status) __attribute__((noreturn));
int    wait(int *status);              // returns child pid, -1 if no children
int    read(int fd, void *buf, int n);
int    write(int fd, const void *buf, int n);
int    getpid(void);
int    exec(const char *name, char **argv);
int    sleep(int ticks);               // 1 tick = 10 ms
int    uptime(void);                   // ticks since boot
int    yield(void);
void  *sbrk(long n);
int    kill(int pid);
int    ps(void);
int    cpuid(void);                    // CPU this call ran on
void   shutdown(void) __attribute__((noreturn));
long   meminfo(void);                  // free physical memory, bytes
int    progs(void);                    // list installed programs
int    ncpu(void);                     // CPUs online

// ulib.c
uint64 strlen(const char *s);
int    strcmp(const char *a, const char *b);
char  *strcpy(char *dst, const char *src);
char  *strchr(const char *s, int c);
void  *memset(void *dst, int c, uint64 n);
void  *memmove(void *dst, const void *src, uint64 n);
void  *memcpy(void *dst, const void *src, uint64 n);
int    atoi(const char *s);
char  *gets(char *buf, int max);
int    printf(const char *fmt, ...);
int    fprintf(int fd, const char *fmt, ...);
void  *malloc(uint64 n);
void   free(void *p);

#define TICKS_PER_SEC 100
