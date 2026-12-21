/* SPDX-License-Identifier: GPL-2.0 */
/*
 * PS/2 aux port. QEMU hands its emulated pointer to this port by default,
 * so the desktop polls it next to the USB HID mouse.
 */

#include <asm/io.h>
#include <asm/irq.h>
#include <kernel/input.h>
#include <kernel/keyboard.h>
#include <kernel/types.h>

#define PS2_STATUS 0x64
#define PS2_DATA   0x60
#define IRQ_MOUSE  12

static int ps2_ready;
static u8 packet[4];
static int packet_size = 3;
static int packet_index;

static void ps2_mouse_irq(void);

static void ps2_wait_write(void)
{
	int i;

	for (i = 0; i < 100000; i++) {
		if (!(inb(PS2_STATUS) & 0x02))
			return;
	}
}

static void ps2_cmd(u8 cmd)
{
	ps2_wait_write();
	outb(cmd, PS2_STATUS);
}

static void ps2_write_aux(u8 data)
{
	ps2_cmd(0xd4);
	ps2_wait_write();
	outb(data, PS2_DATA);
}

static void ps2_flush(void)
{
	int i;

	for (i = 0; i < 32 && (inb(PS2_STATUS) & 0x01); i++)
		(void)inb(PS2_DATA);
}

void ps2_mouse_init(void)
{
	u8 config;

	ps2_cmd(0xa7);		/* disable the auxiliary port */
	ps2_flush();
	ps2_cmd(0xa8);		/* enable the auxiliary port */

	ps2_cmd(0x20);		/* read controller configuration byte */
	ps2_wait_write();
	config = inb(PS2_DATA);
	config &= (u8)~0x20;	/* aux clock on */
	config |= 0x02;		/* route the auxiliary port to IRQ12 */
	ps2_cmd(0x60);
	ps2_wait_write();
	outb(config, PS2_DATA);

	ps2_write_aux(0xf6);	/* set defaults */
	ps2_flush();
	/* IntelliMouse magic: sample rates 200, 100, 80 then read device id. */
	ps2_write_aux(0xf3);
	ps2_write_aux(200);
	ps2_flush();
	ps2_write_aux(0xf3);
	ps2_write_aux(100);
	ps2_flush();
	ps2_write_aux(0xf3);
	ps2_write_aux(80);
	ps2_flush();
	ps2_write_aux(0xf2);
	{
		int i;
		int got = 0;

		for (i = 0; i < 100000 && got < 4; i++) {
			u8 status = inb(PS2_STATUS);

			if (!(status & 0x01))
				continue;
			if (!(status & 0x20))
				continue;
			{
				u8 v = inb(PS2_DATA);

				got++;
				if (v == 0x03) {
					packet_size = 4;
					break;
				}
				if (v != 0xfa)
					break;
			}
		}
	}
	ps2_write_aux(0xf4);	/* enable data reporting */
	ps2_flush();

	irq_set_handler(IRQ_MOUSE, ps2_mouse_irq);
	irq_enable(IRQ_MOUSE);

	ps2_ready = 1;
}

static int ps2_byte(u8 data)
{
	if (packet_index == 0 && !(data & 0x08))
		return 0;

	packet[packet_index++] = data;
	if (packet_index < packet_size)
		return 0;

	packet_index = 0;

	if (packet[0] & 0xc0)
		return 0;	/* overflow bits */
	if (packet_size == 4 && !(packet[0] & 0x08))
		return 0;

	{
		int dx = (int)packet[1] - ((packet[0] & 0x10) ? 256 : 0);
		int dy = (int)packet[2] - ((packet[0] & 0x20) ? 256 : 0);
		s8 wheel = 0;

		if (packet_size == 4) {
			u8 w = packet[3] & 0x0f;

			if (w & 8)
				w = (u8)(w | 0xf0);
			wheel = (s8)w;
		}
		input_mouse_push_wheel((s8)dx, (s8)(-dy), packet[0] & 0x07,
				       wheel);
	}

	return 1;
}

/* IRQ12 handler: drain the auxiliary port and feed the desktop. */
static void ps2_mouse_irq(void)
{
	int guard = 0;

	while ((inb(PS2_STATUS) & 0x01) && guard++ < 16) {
		u8 status = inb(PS2_STATUS);

		if (!(status & 0x20))
			break;
		ps2_byte(inb(PS2_DATA));
	}
}

int ps2_mouse_poll(void)
{
	int moved = 0;
	int guard = 0;

	if (!ps2_ready)
		return 0;

	while ((inb(PS2_STATUS) & 0x01) && guard++ < 16) {
		u8 status = inb(PS2_STATUS);

		if (!(status & 0x20))
			break;
		if (ps2_byte(inb(PS2_DATA)))
			moved = 1;
	}

	return moved;
}
