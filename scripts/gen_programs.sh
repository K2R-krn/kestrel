#!/bin/sh
# Generates build/kernel/programs.S: embeds each user ELF in the kernel's
# read-only data, plus a table { name, start, end } that exec() searches.
# (A real OS would read these from a disk; this kernel has no file system yet.)

echo '.section .rodata'
for p in "$@"; do
    echo '.balign 16'
    echo "prog_${p}_start: .incbin \"build/user/_${p}\""
    echo "prog_${p}_end:"
done
echo '.balign 8'
echo '.global programs'
echo 'programs:'
for p in "$@"; do
    echo "    .quad name_${p}, prog_${p}_start, prog_${p}_end"
done
echo '    .quad 0, 0, 0'
for p in "$@"; do
    echo "name_${p}: .asciz \"${p}\""
done
