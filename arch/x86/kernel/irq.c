/* SPDX-License-Identifier: GPL-2.0 */
#include <asm/io.h>
#include <asm/irq.h>
#include <kernel/types.h>

#define PIC1_CMD  0x20
#define PIC1_DATA 0x21
#define PIC2_CMD  0xa0
#define PIC2_DATA 0xa1
#define PIC_EOI   0x20

#define ICW1_INIT 0x10
#define ICW1_ICW4 0x01
#define ICW4_8086 0x01

static irq_handler_t irq_handlers[NR_IRQS];
static u16 irq_masks = 0xffff;

void pic_init(void)
{
	u16 base = PIC1_CMD;
	u16 slave = PIC2_CMD;

	outb(ICW1_INIT | ICW1_ICW4, base);
	io_wait();
	outb(ICW1_INIT | ICW1_ICW4, slave);
	io_wait();

	outb(0x20, base + 1);
	io_wait();
	outb(0x28, slave + 1);
	io_wait();

	outb(0x04, base + 1);
	io_wait();
	outb(0x02, slave + 1);
	io_wait();

	outb(ICW4_8086, base + 1);
	io_wait();
	outb(ICW4_8086, slave + 1);
	io_wait();

	irq_masks = 0xffff;
	outb((u8)(irq_masks & 0xff), PIC1_DATA);
	outb((u8)((irq_masks >> 8) & 0xff), PIC2_DATA);
}

void irq_set_handler(unsigned int irq, irq_handler_t handler)
{
	if (irq < NR_IRQS)
		irq_handlers[irq] = handler;
}

void irq_enable(unsigned int irq)
{
	if (irq >= NR_IRQS)
		return;

	irq_masks &= (u16)~(1u << irq);
	if (irq < 8) {
		outb((u8)(irq_masks & 0xff), PIC1_DATA);
	} else {
		/* The slave PIC reaches the CPU through the master's IRQ2. */
		irq_masks &= (u16)~(1u << IRQ_CASCADE);
		outb((u8)(irq_masks & 0xff), PIC1_DATA);
		outb((u8)((irq_masks >> 8) & 0xff), PIC2_DATA);
	}
}

void irq_disable(unsigned int irq)
{
	if (irq >= NR_IRQS)
		return;

	irq_masks |= (u16)(1u << irq);
	if (irq < 8)
		outb((u8)(irq_masks & 0xff), PIC1_DATA);
	else
		outb((u8)((irq_masks >> 8) & 0xff), PIC2_DATA);
}

void do_irq(u64 vector)
{
	unsigned int irq = (unsigned int)vector;

	if (irq >= NR_IRQS) {
		outb(PIC_EOI, PIC1_CMD);
		return;
	}

	/*
	 * The timer handler may switch tasks and never return through this
	 * frame, so acknowledge IRQ0 before calling it.  Later timer ticks
	 * must not be blocked by an in-service IRQ0.
	 */
	if (irq == IRQ_TIMER)
		outb(PIC_EOI, PIC1_CMD);

	if (irq_handlers[irq])
		irq_handlers[irq]();

	if (irq >= 8) {
		outb(PIC_EOI, PIC2_CMD);
		outb(PIC_EOI, PIC1_CMD);
	} else if (irq != IRQ_TIMER) {
		outb(PIC_EOI, PIC1_CMD);
	}
}
