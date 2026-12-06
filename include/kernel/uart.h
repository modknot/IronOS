/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_UART_H
#define _IRONOS_UART_H

#define UART_PORT_COM1 0x3f8

void uart_init(void);
void uart_putc(char c);
int uart_getc(void);
int uart_rx_ready(void);

#endif /* _IRONOS_UART_H */
