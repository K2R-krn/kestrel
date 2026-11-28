/* Kernel linker script: where each section lives in physical memory. */
ENTRY(_start)

SECTIONS
{
    . = 0x40100000;             /* 1 MB into RAM; QEMU puts the device tree at 0x40000000 */
    PROVIDE(__kernel_start = .);

    .text : {
        KEEP(*(.text.boot))     /* _start must come first */
        *(.text .text.*)
    }
    . = ALIGN(4096);
    PROVIDE(etext = .);

    .rodata : { *(.rodata .rodata.*) }
    . = ALIGN(4096);
    PROVIDE(erodata = .);

    .data : { *(.data .data.*) }

    .bss : {
        __bss_start = .;
        *(.bss .bss.*)
        *(COMMON)
        . = ALIGN(16);
        __bss_end = .;
    }
    . = ALIGN(4096);
    PROVIDE(end = .);           /* first free page: the page allocator starts here */

    /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
}
