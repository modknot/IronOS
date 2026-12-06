/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _ASM_X86_IRQ_H
#define _ASM_X86_IRQ_H

#define NR_IRQS 16

#define IRQ_TIMER 0
#define IRQ_KEYBOARD 1
#define IRQ_CASCADE 2
#define IRQ_SERIAL 4

typedef void (*irq_handler_t)(void);

void pic_init(void);
void irq_set_handler(unsigned int irq, irq_handler_t handler);
void irq_enable(unsigned int irq);
void irq_disable(unsigned int irq);
void do_irq(u64 vector);

#endif /* _ASM_X86_IRQ_H */
