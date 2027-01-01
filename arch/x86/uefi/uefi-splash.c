/* SPDX-License-Identifier: GPL-2.0 */
#include <kernel/font8x16.h>
#include <kernel/types.h>
#include <ironos/version.h>

#include "uefi-console.h"

static int splash_mode;	/* 1 starting, 2 error */
static u32 splash_width;
static u32 splash_height;

int fb_splash_is_active(void)
{
	return splash_mode != 0;
}

static void sp_fill(u32 x, u32 y, u32 w, u32 h, u32 rgb)
{
	u32 color = rgb & 0xffffff;
	u32 yy, xx;

	for (yy = 0; yy < h; yy++) {
		u32 py = y + yy;

		if (py >= splash_height)
			break;
		for (xx = 0; xx < w; xx++) {
			u32 px = x + xx;

			if (px >= splash_width)
				break;
			fb_ptr[(u64)py * fb_stride + px] = color;
		}
	}
}

static void sp_char(int x, int y, int scale, char ch, u32 rgb)
{
	const unsigned char *glyph;
	int gx, gy;

	if (ch < 32 || ch > 126)
		return;
	glyph = font8x16[ch - 32];
	for (gy = 0; gy < 16; gy++) {
		u8 bits = glyph[gy];

		for (gx = 0; gx < 8; gx++) {
			if (bits & (0x80 >> gx))
				sp_fill((u32)(x + gx * scale),
					(u32)(y + gy * scale),
					(u32)scale, (u32)scale, rgb);
		}
	}
}

static void sp_text(int y, const char *s, int scale, u32 rgb)
{
	int len = 0;
	int width;
	int x;
	int i;

	if (!s)
		return;
	while (s[len])
		len++;
	width = len * 8 * scale;
	x = (int)((splash_width - (u32)width) / 2);
	if (x < 0)
		x = 0;
	for (i = 0; i < len; i++)
		sp_char(x + i * 8 * scale, y, scale, s[i], rgb);
}

static void sp_background(u32 top, u32 bottom)
{
	u32 y, yy;
	u32 r0 = (top >> 16) & 0xff, g0 = (top >> 8) & 0xff, b0 = top & 0xff;
	u32 r1 = (bottom >> 16) & 0xff, g1 = (bottom >> 8) & 0xff, b1 = bottom & 0xff;

	splash_width = fb_width;
	splash_height = fb_height;
	sp_fill(0, 0, splash_width, splash_height, top);
	for (yy = 0; yy < splash_height; yy++) {
		u32 t = splash_height > 1 ? yy * 255U / (splash_height - 1) : 0;
		u32 r = r0 + (r1 - r0) * t / 255U;
		u32 g = g0 + (g1 - g0) * t / 255U;
		u32 b = b0 + (b1 - b0) * t / 255U;
		u32 color = (r << 16) | (g << 8) | b;

		for (y = 0; y < splash_width; y++)
			fb_ptr[(u64)yy * fb_stride + y] = color;
	}
}

static void sp_logo(u32 cy)
{
	u32 box = 76;
	u32 bx = (splash_width - box) / 2;
	u32 by = cy > 190 ? cy - 190 : 24;
	u32 i;

	sp_fill(bx, by, box, box, 0x2f7df6);
	sp_fill(bx, by, box, 3, 0x60cdff);
	sp_fill(bx + box - 3, by, 3, box, 0x1d4ed8);
	sp_char((int)(bx + 20), (int)(by + 6), 4, 'I', 0xffffff);
	for (i = 0; i < 3; i++)
		sp_fill(bx + 18 + i * 14, by + box - 12, 8, 2,
			0xa9d4ff);
}

void fb_splash_show(int percent, const char *label)
{
	u32 sw, sh;
	u32 bar_w, bar_h, bx, by;
	u32 fill;

	splash_mode = 1;
	sp_background(0x090f1b, 0x17253b);
	sw = splash_width;
	sh = splash_height;

	sp_logo(sh / 2);
	sp_text((int)sh / 2 + 22, "IronOS", 4, 0xf5f8ff);
	sp_text((int)sh / 2 + 92, "A calm, self-contained desktop", 2, 0x8ea6c4);
	sp_text((int)sh / 2 + 124,
		"IronOS " IRONOS_VERSION "  /  UEFI x86_64", 1, 0x6f87a6);

	bar_w = sw / 3;
	if (bar_w < 280)
		bar_w = 280;
	if (bar_w > 480)
		bar_w = 480;
	bar_h = 8;
	bx = (sw - bar_w) / 2;
	by = sh * 2 / 3 + 28;
	sp_fill(bx - 1, by - 1, bar_w + 2, bar_h + 2, 0x2a3c56);
	sp_fill(bx, by, bar_w, bar_h, 0x121d2e);
	if (percent < 0)
		percent = 0;
	if (percent > 100)
		percent = 100;
	fill = bar_w * (u32)percent / 100U;
	if (fill)
		sp_fill(bx, by, fill, bar_h, 0x60cdff);
	if (label)
		sp_text((int)by + 22, label, 2, 0xb7c9de);
	else
		sp_text((int)by + 22, "Starting IronOS", 2, 0xb7c9de);
}

void fb_splash_error(const char *msg)
{
	u32 sw = fb_width;
	u32 sh = fb_height;
	u32 cw, ch, x, y;
	char line[56];
	int len, row;
	const char *p;

	splash_mode = 2;
	splash_width = sw;
	splash_height = sh;
	sp_background(0x120a10, 0x1a1018);

	cw = sw > 680 ? 640 : sw - 40;
	ch = sh > 360 ? 280 : sh - 40;
	x = (sw - cw) / 2;
	y = (sh - ch) / 2;
	sp_fill(x, y, cw, ch, 0x1d141b);
	sp_fill(x, y, cw, 4, 0xc42b1c);
	sp_fill(x, y + ch - 1, cw, 1, 0x5a2a34);

	sp_text((int)y + 42, "IronOS could not start", 2, 0xf7f2f4);
	sp_text((int)y + 78, "The system stopped during boot.", 1, 0xb9a6ae);

	p = msg ? msg : "unknown error";
	row = 0;
	while (*p && row < 4) {
		len = 0;
		while (*p && len < (int)sizeof(line) - 1) {
			line[len++] = *p++;
			if (len == 52)
				break;
		}
		line[len] = '\0';
		sp_fill(x + 28, y + 112 + row * 26, cw - 56, 1, 0x3b2730);
		sp_text((int)y + 124 + row * 26, line, 1, 0xd8c9cf);
		row++;
	}
	sp_fill(x + cw / 2 - 70, y + ch - 46, 140, 1, 0x5a2a34);
	sp_text((int)y + ch - 32, "Check the serial log, then restart.", 1, 0x9b8790);
}
