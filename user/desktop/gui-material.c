/* SPDX-License-Identifier: GPL-2.0 */

#include <ironos/io/gfx.h>
#include <ironos/io/types.h>

#include "gui.h"

static int round_inset(int y, int h, int r)
{
	int dy, dx, rr;

	if (r <= 0)
		return 0;
	if (y >= r && y < h - r)
		return 0;

	dy = y < r ? r - y - 1 : y - (h - r);
	rr = r * r - dy * dy;
	if (rr <= 0)
		return r;

	dx = 0;
	while ((dx + 1) * (dx + 1) <= rr)
		dx++;

	return r - dx;
}

static int round_top_inset(int y, int r)
{
	int dy, dx, rr;

	if (r <= 0 || y >= r)
		return 0;

	dy = r - y - 1;
	rr = r * r - dy * dy;
	dx = 0;
	while ((dx + 1) * (dx + 1) <= rr)
		dx++;

	return r - dx;
}

u32 gui_color_lighten(u32 rgb, int amount)
{
	u32 r = (rgb >> 16) & 0xff;
	u32 g = (rgb >> 8) & 0xff;
	u32 b = rgb & 0xff;

	r = r + (255 - r) * amount / 100;
	g = g + (255 - g) * amount / 100;
	b = b + (255 - b) * amount / 100;
	return (r << 16) | (g << 8) | b;
}

u32 gui_color_darken(u32 rgb, int amount)
{
	u32 r = (rgb >> 16) & 0xff;
	u32 g = (rgb >> 8) & 0xff;
	u32 b = rgb & 0xff;

	r = r * (100 - amount) / 100;
	g = g * (100 - amount) / 100;
	b = b * (100 - amount) / 100;
	return (r << 16) | (g << 8) | b;
}

void gui_fill_round_rect(int x, int y, int w, int h, int r, u32 color)
{
	int yy;

	if (w <= 0 || h <= 0)
		return;

	for (yy = 0; yy < h; yy++) {
		int inset = round_inset(yy, h, r);
		int x0 = x + inset;
		int x1 = x + w - inset;

		if (x1 <= x0)
			continue;
		gfx_fill(x0, y + yy, x1 - x0, 1, color);
		if (inset > 0) {
			gfx_blend_pixel(x0 - 1, y + yy, color, 128);
			gfx_blend_pixel(x1, y + yy, color, 128);
		}
	}
}

void gui_blend_round_rect(int x, int y, int w, int h, int r, u32 color, u8 alpha)
{
	int yy;

	if (w <= 0 || h <= 0 || alpha == 0)
		return;

	for (yy = 0; yy < h; yy++) {
		int inset = round_inset(yy, h, r);
		int x0 = x + inset;
		int x1 = x + w - inset;

		if (x1 <= x0)
			continue;
		gfx_blend_fill(x0, y + yy, x1 - x0, 1, color, alpha);
		if (inset > 0) {
			gfx_blend_pixel(x0 - 1, y + yy, color, alpha / 2);
			gfx_blend_pixel(x1, y + yy, color, alpha / 2);
		}
	}
}

void gui_fill_round_top_rect(int x, int y, int w, int h, int r, u32 color)
{
	int yy;

	for (yy = 0; yy < h; yy++) {
		int inset = round_top_inset(yy, r);
		int x0 = x + inset;
		int x1 = x + w - inset;

		if (x1 <= x0)
			continue;
		gfx_fill(x0, y + yy, x1 - x0, 1, color);
		if (inset > 0) {
			gfx_blend_pixel(x0 - 1, y + yy, color, 128);
			gfx_blend_pixel(x1, y + yy, color, 128);
		}
	}
}

void gui_blend_round_top_rect(int x, int y, int w, int h, int r, u32 color, u8 alpha)
{
	int yy;

	for (yy = 0; yy < h; yy++) {
		int inset = round_top_inset(yy, r);
		int x0 = x + inset;
		int x1 = x + w - inset;

		if (x1 <= x0)
			continue;
		gfx_blend_fill(x0, y + yy, x1 - x0, 1, color, alpha);
		if (inset > 0) {
			gfx_blend_pixel(x0 - 1, y + yy, color, alpha / 2);
			gfx_blend_pixel(x1, y + yy, color, alpha / 2);
		}
	}
}

void gui_round_rect_outline(int x, int y, int w, int h, int r, u32 color,
			    int thickness)
{
	int yy;
	int t;

	if (thickness < 1)
		thickness = 1;

	for (yy = 0; yy < h; yy++) {
		int inset = round_inset(yy, h, r);

		for (t = 0; t < thickness; t++) {
			int ti = inset + t;
			int x0 = x + ti;
			int x1 = x + w - ti;

			if (x1 <= x0)
				continue;
			if (yy < thickness || yy >= h - thickness) {
				gfx_fill(x0, y + yy, x1 - x0, 1, color);
			} else {
				gfx_fill(x0, y + yy, 1, 1, color);
				gfx_fill(x1 - 1, y + yy, 1, 1, color);
			}
		}
	}
}

/*
 * Soft contact shadow.  Instead of filling several full rectangles (which
 * would be expensive), draw four fading bands around the window perimeter.
 * The window body covers the centre afterwards.
 */
void gui_draw_shadow(int x, int y, int w, int h, int r, int spread, u8 alpha)
{
	int i;

	(void)r;

	if (spread <= 0 || alpha == 0)
		return;

	for (i = 1; i <= spread; i++) {
		u8 a = (u8)((u32)alpha * (spread - i + 1) / spread);

		if (a == 0)
			continue;

		/* Top and bottom bands. */
		gfx_blend_fill(x - spread, y - i, w + spread * 2, 1,
			       0x000000, a);
		gfx_blend_fill(x - spread, y + h + i - 1, w + spread * 2, 1,
			       0x000000, a);

		/* Left and right bands, kept clear of the corners. */
		gfx_blend_fill(x - i, y, 1, h, 0x000000, a);
		gfx_blend_fill(x + w + i - 1, y, 1, h, 0x000000, a);
	}
}

void gui_vertical_gradient_round_top(int x, int y, int w, int h, int r,
				     u32 top, u32 bottom)
{
	int yy;
	u32 tr = (top >> 16) & 0xff, tg = (top >> 8) & 0xff, tb = top & 0xff;
	u32 br = (bottom >> 16) & 0xff, bg = (bottom >> 8) & 0xff;
	u32 bb = bottom & 0xff;

	for (yy = 0; yy < h; yy++) {
		int inset = round_top_inset(yy, r);
		int x0 = x + inset;
		int x1 = x + w - inset;
		u32 cr, cg, cb, c;

		if (x1 <= x0)
			continue;

		if (h <= 1) {
			cr = tr;
			cg = tg;
			cb = tb;
		} else {
			cr = (tr * (u32)(h - 1 - yy) + br * (u32)yy) /
			     (u32)(h - 1);
			cg = (tg * (u32)(h - 1 - yy) + bg * (u32)yy) /
			     (u32)(h - 1);
			cb = (tb * (u32)(h - 1 - yy) + bb * (u32)yy) /
			     (u32)(h - 1);
		}
		c = (cr << 16) | (cg << 8) | cb;

		gfx_fill(x0, y + yy, x1 - x0, 1, c);
		if (inset > 0) {
			gfx_blend_pixel(x0 - 1, y + yy, c, 128);
			gfx_blend_pixel(x1, y + yy, c, 128);
		}
	}
}

/* Full rounded gradient used by app tiles (both top and bottom corners). */
void gui_vertical_gradient_round(int x, int y, int w, int h, int r,
				 u32 top, u32 bottom)
{
	int yy;

	for (yy = 0; yy < h; yy++) {
		int inset = round_inset(yy, h, r);
		int x0 = x + inset;
		int x1 = x + w - inset;
		u32 c = top;

		if (x1 <= x0)
			continue;
		if (h > 1) {
			u32 tr = (top >> 16) & 0xff, tg = (top >> 8) & 0xff;
			u32 tb = top & 0xff;
			u32 br = (bottom >> 16) & 0xff, bg = (bottom >> 8) & 0xff;
			u32 bb = bottom & 0xff;
			u32 cr = (tr * (u32)(h - 1 - yy) + br * (u32)yy) /
				 (u32)(h - 1);
			u32 cg = (tg * (u32)(h - 1 - yy) + bg * (u32)yy) /
				 (u32)(h - 1);
			u32 cb = (tb * (u32)(h - 1 - yy) + bb * (u32)yy) /
				 (u32)(h - 1);

			c = (cr << 16) | (cg << 8) | cb;
		}
		gfx_fill(x0, y + yy, x1 - x0, 1, c);
		if (inset > 0) {
			gfx_blend_pixel(x0 - 1, y + yy, c, 128);
			gfx_blend_pixel(x1, y + yy, c, 128);
		}
	}
}

void gui_top_highlight(int x, int y, int w, int r, u8 alpha)
{
	if (w <= r * 2)
		return;

	gfx_blend_fill(x + r, y, w - r * 2, 1, 0xffffff, alpha);
}

/*
 * Acrylic noise layer.  Fluent acrylic is blur + tint + a very low-alpha
 * luminosity noise; without it the glass looks like plain alpha blending.
 * Sampling every third pixel keeps this cheap on a software compositor.
 */
void gui_acrylic_noise(int x, int y, int w, int h, int r, u8 alpha)
{
	int yy;

	if (alpha == 0 || w <= 0 || h <= 0)
		return;

	for (yy = 0; yy < h; yy += 3) {
		int inset = round_inset(yy, h, r);
		int x0 = x + inset;
		int x1 = x + w - inset;

		for (int xx = x0; xx < x1; xx += 3) {
			u32 hsh = (u32)xx * 374761393u +
				  (u32)(y + yy) * 668265263u;

			hsh = (hsh ^ (hsh >> 13)) * 1274126177u;
			hsh ^= hsh >> 16;

			gfx_blend_pixel(xx, y + yy,
					(hsh & 1) ? 0xffffff : 0x000000, alpha);
		}
	}
}
