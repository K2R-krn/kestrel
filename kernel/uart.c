// uart.c: driver for the ARM PL011 UART, QEMU's serial port.
// Output is polled (spin until there's room in the transmit FIFO).
// Input is interrupt-driven: each received byte raises IRQ 33.

#include "types.h"
#include "arm.h"
#include "memlayout.h"
#include "defs.h"

// PL011 register offsets (ARM PrimeCell UART TRM)
#define UART_DR    0x00   // data
#define UART_FR    0x18   // flags
#define UART_LCRH  0x2c   // line control
#define UART_CR    0x30   // control
#define UART_IMSC  0x38   // interrupt mask
#define UART_ICR   0x44   // interrupt clear

#define FR_RXFE (1 << 4)  // receive FIFO empty
#define FR_TXFF (1 << 5)  // transmit FIFO full

#define REG(off) (UART0_BASE + (off))

void uart_init(void)
{
    mmio_write32(REG(UART_CR), 0);                  // disable while configuring
    mmio_write32(REG(UART_ICR), 0x7ff);             // clear pending interrupts
    mmio_write32(REG(UART_LCRH), (3 << 5));         // 8 data bits, FIFOs off
    mmio_write32(REG(UART_IMSC), (1 << 4) | (1 << 6)); // RX + RX-timeout interrupts
    mmio_write32(REG(UART_CR), (1 << 0) | (1 << 8) | (1 << 9)); // enable, TX, RX
}

void uart_putc(char c)
{
    while (mmio_read32(REG(UART_FR)) & FR_TXFF)
        ;
    mmio_write32(REG(UART_DR), (uint32)c);
}

int uart_getc(void)
{
    if (mmio_read32(REG(UART_FR)) & FR_RXFE)
        return -1;
    return mmio_read32(REG(UART_DR)) & 0xff;
}

// Called from the IRQ handler: drain every byte waiting in the UART.
void uart_intr(void)
{
    int c;
    while ((c = uart_getc()) >= 0)
        console_intr(c);
    mmio_write32(REG(UART_ICR), (1 << 4) | (1 << 6));
}
