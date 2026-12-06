/* SPDX-License-Identifier: GPL-2.0 */
#include <asm/io.h>
#include <kernel/types.h>
#include <kernel/vga.h>

#define VGA_WIDTH  80
#define VGA_HEIGHT 25
#define VGA_MEMORY ((volatile u16 *)0xb8000)
#define VGA_CRTC_INDEX 0x3d4
#define VGA_CRTC_DATA  0x3d5

static unsigned int cursor_x;
static unsigned int cursor_y;
static u8 color = 0x07;

static void vga_update_cursor(void)
{
	u16 pos = (u16)(cursor_y * VGA_WIDTH + cursor_x);

	outb(0x0f, VGA_CRTC_INDEX);
	outb((u8)(pos & 0xff), VGA_CRTC_DATA);
	outb(0x0e, VGA_CRTC_INDEX);
	outb((u8)((pos >> 8) & 0xff), VGA_CRTC_DATA);
}

static void vga_scroll(void)
{
	unsigned int i;

	if (cursor_y < VGA_HEIGHT)
		return;

	for (i = 0; i < (VGA_HEIGHT - 1) * VGA_WIDTH; i++)
		VGA_MEMORY[i] = VGA_MEMORY[i + VGA_WIDTH];

	for (i = (VGA_HEIGHT - 1) * VGA_WIDTH; i < VGA_HEIGHT * VGA_WIDTH; i++)
		VGA_MEMORY[i] = (u16)((color << 8) | ' ');

	cursor_y = VGA_HEIGHT - 1;
}

void vga_clear(void)
{
	unsigned int i;

	for (i = 0; i < VGA_WIDTH * VGA_HEIGHT; i++)
		VGA_MEMORY[i] = (u16)((color << 8) | ' ');

	cursor_x = 0;
	cursor_y = 0;
	vga_update_cursor();
}

void vga_init(void)
{
	vga_clear();
}

void vga_putc(char c)
{
	switch (c) {
	case '\n':
		cursor_x = 0;
		cursor_y++;
		break;
	case '\r':
		cursor_x = 0;
		break;
	case '\t':
		cursor_x = (cursor_x + 8) & ~7u;
		break;
	case '\b':
		if (cursor_x) {
			cursor_x--;
			VGA_MEMORY[cursor_y * VGA_WIDTH + cursor_x] =
				(u16)((color << 8) | ' ');
		}
		break;
	default:
		if ((unsigned char)c < 32)
			break;
		VGA_MEMORY[cursor_y * VGA_WIDTH + cursor_x] =
			(u16)((color << 8) | (unsigned char)c);
		cursor_x++;
		break;
	}

	if (cursor_x >= VGA_WIDTH) {
		cursor_x = 0;
		cursor_y++;
	}

	vga_scroll();
	vga_update_cursor();
}
