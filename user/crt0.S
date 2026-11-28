// crt0.S: where every user program starts. exec() already put argc in x0
// and argv in x1, and set up the stack, so: call main, then exit with its
// return value.

.section .text.start
.global _start
_start:
    bl      main
    bl      exit
1:  b       1b
