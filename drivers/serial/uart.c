/* SPDX-License-Identifier: GPL-2.0 */
#include <asm/io.h>
#include <kernel/types.h>
#include <kernel/uart.h>

#define UART_DATA   0
#define UART_IER    1
#define UART_FCR    2
#define UART_LCR    3
#define UART_MCR    4
#define UART_LSR    5
#define UART_DLL    0
#define UART_DLM    1

#define LSR_DATA_READY 0x01
#define LSR_THR_EMPTY  0x20

void uart_init(void)
{
	u16 base = UART_PORT_COM1;

	outb(0x00, base + UART_IER);
	outb(0x80, base + UART_LCR);
	outb(0x01, base + UART_DLL);
	outb(0x00, base + UART_DLM);
	outb(0x03, base + UART_LCR);
	outb(0xc7, base + UART_FCR);
	outb(0x0b, base + UART_MCR);
}

void uart_putc(char c)
{
	u16 base = UART_PORT_COM1;
	unsigned int spin = 0;

	if (c == '\n')
		uart_putc('\r');

	while (!(inb(base + UART_LSR) & LSR_THR_EMPTY)) {
		if (++spin > 100000)
			break;
	}

	outb((u8)c, base + UART_DATA);
}

int uart_rx_ready(void)
{
	return !!(inb(UART_PORT_COM1 + UART_LSR) & LSR_DATA_READY);
}

int uart_getc(void)
{
	if (!uart_rx_ready())
		return -1;

	return (int)inb(UART_PORT_COM1 + UART_DATA);
}
