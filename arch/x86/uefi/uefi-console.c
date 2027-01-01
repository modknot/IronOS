/* SPDX-License-Identifier: GPL-2.0 */
#include <asm/io.h>
#include <kernel/font8x16.h>
#include <kernel/types.h>

#include "uefi-console.h"

u32 *fb_ptr;
u32 fb_width;
u32 fb_height;
u32 fb_stride;
u32 fb_fmt;
u32 *fb2_ptr;
u32 fb2_width;
u32 fb2_height;
u32 fb2_stride;
u32 fb2_fmt;
u32 fg_rgb = 0x00ffffff;
u32 bg_rgb = 0x0000aa;
u32 cur_col;
u32 cur_row;
u32 cols;
u32 rows;

void serial_init(void)
{
	outb(0x00, 0x3F8 + 1);
	outb(0x80, 0x3F8 + 3);
	outb(0x01, 0x3F8 + 0);
	outb(0x00, 0x3F8 + 1);
	outb(0x03, 0x3F8 + 3);
	outb(0xC7, 0x3F8 + 2);
	outb(0x0B, 0x3F8 + 4);
}

void serial_putc(char c)
{
	while (!(inb(0x3F8 + 5) & 0x20))
		;
	outb((u8)c, 0x3F8);
}

void serial_puts(const char *s)
{
	while (*s)
		serial_putc(*s++);
}

void serial_hex(u64 v)
{
	char buf[17];
	int i = 16;

	buf[16] = 0;
	if (!v) {
		serial_putc('0');
		return;
	}
	while (v && i > 0) {
		int d = (int)(v & 15);

		buf[--i] = (char)(d < 10 ? '0' + d : 'a' + d - 10);
		v >>= 4;
	}
	serial_puts(&buf[i]);
}

/* Pack an 0xRRGGBB color into the framebuffer pixel format. */
static u32 fb_pack(u32 rgb)
{
	/*
	 * QEMU's stdvga scanout is 32-bit RGBX; direct writes do not pass
	 * through the firmware's Blt conversion.
	 */
	return (rgb & 0xffffff);
}

static void fb_fill(u32 x, u32 y, u32 w, u32 h, u32 color)
{
	u32 yy, xx;

	for (yy = 0; yy < h; yy++)
		for (xx = 0; xx < w; xx++)
			fb_ptr[(u64)(y + yy) * fb_stride + x + xx] = color;
}

void fb_clear(u32 rgb)
{
	u32 y, x;
	u32 color = fb_pack(rgb);

	for (y = 0; y < fb_height; y++)
		for (x = 0; x < fb_width; x++)
			fb_ptr[(u64)y * fb_stride + x] = color;
	cur_col = 0;
	cur_row = 0;
}

static void fb_scroll(void)
{
	u32 y, x;

	for (y = 0; y + FONT_H < fb_height; y++)
		for (x = 0; x < fb_width; x++)
			fb_ptr[(u64)y * fb_stride + x] =
				fb_ptr[(u64)(y + FONT_H) * fb_stride + x];
	fb_fill(0, fb_height - FONT_H, fb_width, FONT_H, fb_pack(bg_rgb));
}

static void fb_newline(void)
{
	cur_col = 0;
	cur_row++;
	if (cur_row >= rows) {
		fb_scroll();
		cur_row = rows - 1;
	}
}

void fb_putc(char ch)
{
	const unsigned char *glyph;
	u32 px, py, y, x;
	u32 fgc = fb_pack(fg_rgb);
	u32 bgc = fb_pack(bg_rgb);

	if (fb_splash_is_active())
		return;
	if (ch == '\r') {
		cur_col = 0;
		return;
	}
	if (ch == '\n') {
		fb_newline();
		return;
	}
	if (ch == '\t') {
		cur_col = (cur_col + 4) & ~3u;
		return;
	}
	if (ch == '\b') {
		if (cur_col) {
			cur_col--;
			fb_fill(cur_col * FONT_W, cur_row * FONT_H, FONT_W, FONT_H, bgc);
		}
		return;
	}
	if (ch < 32 || ch > 126)
		return;
	if (cur_col >= cols)
		fb_newline();

	px = cur_col * FONT_W;
	py = cur_row * FONT_H;
	glyph = font8x16[ch - 32];
	for (y = 0; y < FONT_H; y++) {
		u8 bits = glyph[y];

		for (x = 0; x < FONT_W; x++)
			fb_ptr[(u64)(py + y) * fb_stride + px + x] =
				(bits & (0x80 >> x)) ? fgc : bgc;
	}
	cur_col++;
}

void fb_puts(const char *s)
{
	while (*s)
		fb_putc(*s++);
}

void fb_console_clear(void)
{
	if (fb_splash_is_active())
		return;
	fb_clear(bg_rgb);
}
