/* SPDX-License-Identifier: GPL-2.0 */

#include <ironos/io/gfx.h>
#include <ironos/io/types.h>

#include "gui.h"

void gui_fill_circle(int cx, int cy, int r, u32 color)
{
	int dy;

	for (dy = -r; dy <= r; dy++) {
		int dx = 0;
		int limit = r * r - dy * dy;

		while ((dx + 1) * (dx + 1) <= limit)
			dx++;

		gfx_fill(cx - dx, cy + dy, dx * 2 + 1, 1, color);
	}
}

void gui_circle_outline(int cx, int cy, int r, u32 color)
{
	int x = r, y = 0, d = 1 - r;

	while (x >= y) {
		gfx_pixel(cx + x, cy + y, color);
		gfx_pixel(cx - x, cy + y, color);
		gfx_pixel(cx + x, cy - y, color);
		gfx_pixel(cx - x, cy - y, color);
		gfx_pixel(cx + y, cy + x, color);
		gfx_pixel(cx - y, cy + x, color);
		gfx_pixel(cx + y, cy - x, color);
		gfx_pixel(cx - y, cy - x, color);
		y++;
		if (d < 0) {
			d += 2 * y + 1;
		} else {
			x--;
			d += 2 * (y - x) + 1;
		}
	}
}

static void draw_minimize_button(const struct window *w)
{
	int x = w->x + w->w - gui_scale_px(72);
	int y = w->y + gui_scale_px(4);
	int wdt = gui_scale_px(32);
	int hgt = gui_scale_px(20);
	int hover = cursor_x >= x && cursor_x < x + wdt &&
		    cursor_y >= y && cursor_y < y + hgt;

	if (hover)
		gui_fill_round_rect(x, y, wdt, hgt, RADIUS_SM,
				    gui_theme_control_hover());
	gfx_fill(x + gui_scale_px(10), y + gui_scale_px(13),
		 gui_scale_px(12), gui_scale_px(1), COL_TEXT);
}

static void draw_close_button(const struct window *w)
{
	int x = w->x + w->w - gui_scale_px(40);
	int y = w->y + gui_scale_px(4);
	int wdt = gui_scale_px(32);
	int hgt = gui_scale_px(20);
	int hover = cursor_x >= x && cursor_x < x + wdt &&
		    cursor_y >= y && cursor_y < y + hgt;
	int i;
	int mark = gui_scale_px(8);

	if (hover) {
		gui_fill_round_rect(x, y, wdt, hgt, RADIUS_SM, COL_CLOSE);
		gui_round_rect_outline(x, y, wdt, hgt, RADIUS_SM, 0xe06a5a, 1);
	}
	u32 fg = hover ? 0xffffff : gui_theme_text();

	for (i = 0; i < mark; i++) {
		int px = x + gui_scale_px(12) + i;
		int py = y + gui_scale_px(6) + i;

		gfx_fill(px, py, 2, 2, fg);
		gfx_fill(x + gui_scale_px(18) - i, py, 2, 2, fg);
	}
}

void draw_window(const struct window *w)
{
	struct window tmp;
	int anim;
	int close_anim;
	u32 title_top;
	u32 frame;
	int ocx0, ocy0, ocx1, ocy1;

	if (!w->visible || w->minimized || !w->paint)
		return;

	gfx_clip_bounds(&ocx0, &ocy0, &ocx1, &ocy1);

	frame = (w == top_win) ? gui_theme_active_stroke() : COL_BORDER;

	/*
	 * Fluent opening motion: a short zoom from 92% to 100%, anchored at
	 * the window centre.  Input keeps using the final geometry, so a
	 * click during the last frames still lands on the window.
	 */
	anim = (w->app >= 0 && w->app < APP_COUNT) ? gui_win_anim[w->app] : 100;
	close_anim = (w->app >= 0 && w->app < APP_COUNT) ?
		     gui_win_close_anim[w->app] : 0;
	if (close_anim > 0) {
		int gone = 100 - close_anim;
		int eased = gui_ease_in(gone);
		int pct = 100 - 8 * eased / 100;
		int nw = w->w * pct / 100;
		int nh = w->h * pct / 100;

		tmp = *w;
		tmp.w = nw > 4 ? nw : 4;
		tmp.h = nh > 4 ? nh : 4;
		tmp.x = w->x + (w->w - tmp.w) / 2;
		tmp.y = w->y + (w->h - tmp.h) / 2;
		w = &tmp;
	} else if (anim < 100) {
		int eased = gui_ease_out(anim);
		int pct = 92 + 8 * eased / 100;
		int nw = w->w * pct / 100;
		int nh = w->h * pct / 100;

		tmp = *w;
		tmp.w = nw > 4 ? nw : 4;
		tmp.h = nh > 4 ? nh : 4;
		tmp.x = w->x + (w->w - tmp.w) / 2;
		tmp.y = w->y + (w->h - tmp.h) / 2;
		w = &tmp;
	}

	gui_draw_shadow(w->x, w->y, w->w, w->h, WIN_RADIUS,
			gui_scale_px(12), 95);
	gui_draw_shadow(w->x + gui_scale_px(2), w->y + gui_scale_px(3),
			w->w - gui_scale_px(4), w->h, WIN_RADIUS,
			gui_scale_px(4), 60);

	gui_fill_round_rect(w->x, w->y, w->w, w->h, WIN_RADIUS, frame);
	gui_fill_round_rect(w->x + 1, w->y + 1, w->w - 2, w->h - 2,
			    WIN_RADIUS - 1, COL_BODY);

	/* Mica-like title bar: a light top edge fading into the app tint. */
	title_top = gui_color_lighten(w->title_bg, 18);
	gui_vertical_gradient_round_top(w->x + 1, w->y + 1, w->w - 2, TITLE_H,
					WIN_RADIUS - 1, title_top, w->title_bg);
	gui_acrylic_noise(w->x + 1, w->y + 1, w->w - 2, TITLE_H,
			  WIN_RADIUS - 1, 4);
	gui_top_highlight(w->x + 1, w->y + 1, w->w - 2, WIN_RADIUS - 1, 35);
	gfx_blend_fill(w->x + gui_scale_px(10), w->y + TITLE_H,
		       w->w - gui_scale_px(20), 1, 0xffffff, 22);
	gfx_blend_fill(w->x + gui_scale_px(8), w->y + TITLE_H + 1,
		       w->w - gui_scale_px(16), 1, 0x000000, 50);

	if (w->app >= 0)
		draw_app_icon(w->app, w->x + gui_scale_px(8),
			      w->y + gui_scale_px(9), gui_scale_px(22));
	gfx_text_bold_size_transparent(w->x + (w->app >= 0 ?
						gui_scale_px(34) :
						gui_scale_px(10)),
				       w->y + gui_scale_px(8),
				       w->app >= 0 ? gui_app_name(w->app) :
						     w->title,
				       COL_TEXT, FONT_PX_TITLE);
	if (w->resizable)
		draw_minimize_button(w);
	draw_close_button(w);

	{
		int x0 = w->x + 1;
		int y0 = w->y + TITLE_H;
		int x1 = w->x + w->w - 1;
		int y1 = w->y + w->h - 1;

		if (x0 < ocx0)
			x0 = ocx0;
		if (y0 < ocy0)
			y0 = ocy0;
		if (x1 > ocx1)
			x1 = ocx1;
		if (y1 > ocy1)
			y1 = ocy1;
		if (x1 > x0 && y1 > y0) {
			gfx_set_clip_bounds(x0, y0, x1, y1);
			w->paint(w);
		}
		gfx_set_clip_bounds(ocx0, ocy0, ocx1, ocy1);
	}

	/* Re-assert the curved silhouette after opaque content painting. */
	gui_round_rect_outline(w->x, w->y, w->w, w->h, WIN_RADIUS, frame, 1);
}

/*
 * Application artwork used by the task bar, the start menu and the
 * desktop icons.  Every icon is a soft Fluent tile drawn from primitives.
 */
static int icon_sqrt(int v)
{
	int x = 0;

	if (v <= 0)
		return 0;
	while ((x + 1) * (x + 1) <= v)
		x++;
	return x;
}

static void icon_tile_soft(int x, int y, int size, u32 top, u32 bottom)
{
	int r = size / 4;

	if (r < gui_scale_px(7))
		r = gui_scale_px(7);
	gui_vertical_gradient_round(x, y, size, size, r, top, bottom);
	if (size >= gui_scale_px(20)) {
		gui_round_rect_outline(x, y, size, size, r, gui_theme_stroke(), 1);
		gui_top_highlight(x + size / 10, y + 1,
				  size - size / 5, r, 40);
	}
}

void gui_ring(int cx, int cy, int r, int t, u32 color)
{
	for (int dy = -r; dy <= r; dy++) {
		int outer = icon_sqrt(r * r - dy * dy);
		int ir = r - t;
		int inner = ir > 0 ? icon_sqrt(ir * ir - dy * dy) : -1;

		if (inner < 0) {
			gfx_fill(cx - outer, cy + dy, outer * 2 + 1, 1, color);
		} else {
			int seg = outer - inner;

			if (seg > 0) {
				gfx_fill(cx - outer, cy + dy, seg, 1, color);
				gfx_fill(cx + inner + 1, cy + dy, seg, 1, color);
			}
		}
	}
}

static void icon_power_glyph(int cx, int cy, int size, u32 color, int gap)
{
	int r = size * 30 / 100;
	int t = size / 10;

	if (t < 2)
		t = 2;
	for (int dy = -r; dy <= r; dy++) {
		int outer = icon_sqrt(r * r - dy * dy);
		int ir = r - t;
		int inner = ir > 0 ? icon_sqrt(ir * ir - dy * dy) : -1;
		int seg = inner < 0 ? outer + 1 : outer - inner;

		for (int k = 0; k < seg; k++) {
			int px = inner < 0 ? cx - outer + k : cx - outer + k;
			int py = cy + dy;
			int draw = 1;

			if (inner >= 0 && k >= seg)
				draw = 0;
			if (gap && dy < -r * 3 / 10 && px >= cx - gap / 2 &&
			    px <= cx + gap / 2)
				draw = 0;
			if (draw) {
				gfx_pixel(px, py, color);
				if (inner >= 0)
					gfx_pixel(cx + inner + 1 + k, py, color);
			}
		}
	}
	gui_fill_round_rect(cx - t / 2, cy - r - size / 16, t,
			    r * 8 / 10, t / 2, color);
}

void draw_app_icon(int app, int x, int y, int size)
{
	int cx = x + size / 2;
	int cy = y + size / 2;
	int fs = size * 40 / 100;
	int lh;

	if (fs < gui_scale_px(10))
		fs = gui_scale_px(10);
	lh = font_line_height(fs);

	switch (app) {
	case 0: /* Terminal: Fluent command window with prompt. */
		icon_tile_soft(x, y, size, 0xf7fafe, 0xe3edf9);
		{
			int px = x + size / 6;
			int py = y + size / 5;
			int pw = size * 2 / 3;
			int ph = size * 3 / 5;
			int r = size / 9;

			gui_vertical_gradient_round(px, py, pw, ph, r,
						    0x2b8be0, 0x0f5fa8);
			gfx_fill(px + r, py + size / 9, pw - r * 2,
				 gui_scale_px(2), 0xbfe0ff);
			gfx_text_bold_size_transparent(px + size / 12,
						       py + ph / 2 - lh / 2 + size / 24,
						       ">_", 0xffffff, fs);
		}
		break;
	case 1: /* Files: warm yellow folder. */
		icon_tile_soft(x, y, size, 0xfff8e6, 0xffe8b0);
		{
			int fx = x + size / 6;
			int fy = y + size * 3 / 10;
			int fw = size * 2 / 3;
			int fh = size * 2 / 5;
			int r = size / 10;

			gui_fill_round_rect(fx + size / 16, fy - size / 9,
					    fw / 2, size / 7, r, 0xf0b23c);
			gui_vertical_gradient_round(fx, fy, fw, fh, r,
						    0xf7cb5f, 0xe0a02c);
			gfx_fill(fx + r, fy + 1, fw - r * 2, 1, 0xffe9a8);
		}
		break;
	case 2: /* System info: blue info badge. */
		icon_tile_soft(x, y, size, 0xf2f8ff, 0xd9ebff);
		{
			int cr = size * 30 / 100;
			int tw = gfx_text_width_size("i", fs);
			int bar = size / 10;

			gui_fill_circle(cx, cy, cr, 0x0f6cbd);
			gui_fill_circle(cx, cy - cr * 3 / 5, bar / 2, 0xffffff);
			gui_fill_round_rect(cx - bar / 2, cy - cr / 5, bar,
					    cr, bar / 2, 0xffffff);
			(void)tw;
		}
		break;
	case 3: /* Clock: analog clock face. */
		icon_tile_soft(x, y, size, 0xf7f8fc, 0xe2e8f3);
		{
			int cr = size * 32 / 100;
			int t = size / 12;
			int hand = size / 16;

			if (t < 2)
				t = 2;
			if (hand < 2)
				hand = 2;
			gui_fill_circle(cx, cy, cr, 0xffffff);
			gui_ring(cx, cy, cr, t, 0x0f6cbd);
			gfx_fill(cx - hand / 2, cy - cr * 6 / 10, hand,
				 cr * 7 / 10, 0x1b3a66);
			gfx_fill(cx - hand / 2, cy - hand / 2, cr * 6 / 10,
				 hand, 0x1b3a66);
			gui_fill_circle(cx, cy, hand, 0x0f6cbd);
			gfx_fill(cx - 1, cy - cr * 8 / 10, 2, cr * 2 / 10,
				 0xe07a2f);
		}
		break;
	case 4: /* Network: connected nodes. */
		icon_tile_soft(x, y, size, 0xf0fbf7, 0xd4f0e6);
		{
			int r = size / 8;
			int c1x = cx - size / 5, c1y = cy - size / 5;
			int c2x = cx + size / 5, c2y = cy - size / 5;
			int c3x = cx, c3y = cy + size / 5;
			int lw = size / 14;

			if (lw < 1)
				lw = 1;
			gfx_fill(c1x, c1y, c2x - c1x, lw, 0x2e9e80);
			gfx_fill(c1x, c1y, lw, c3y - c1y, 0x2e9e80);
			gfx_fill(c2x, c2y, lw, c3y - c2y, 0x2e9e80);
			gui_fill_circle(c1x + lw / 2, c1y, r, 0x0f6cbd);
			gui_fill_circle(c2x + lw / 2, c2y, r, 0x2b8be0);
			gui_fill_circle(c3x + lw / 2, c3y, r, 0x0f9d7a);
		}
		break;
	case 5: /* Settings: Fluent sliders. */
		icon_tile_soft(x, y, size, 0xf4f8ff, 0xdfeaff);
		{
			int lx = x + size / 5;
			int lw = size * 3 / 5;
			int ly = y + size / 4;
			int step = size / 5;
			int line = size / 18;
			int knob = size / 11;

			if (line < 2)
				line = 2;
			for (int i = 0; i < 3; i++) {
				int y0 = ly + i * step;
				int kx = lx + lw * (i == 1 ? 2 : 1) / 3;

				gui_fill_round_rect(lx, y0, lw, line,
						    line / 2, 0xb9d5f5);
				gui_fill_round_rect(lx, y0, kx - lx, line,
						    line / 2, 0x0f6cbd);
				gui_fill_circle(kx, y0 + line / 2, knob, 0xffffff);
				gui_ring(kx, y0 + line / 2, knob, 2, 0x0f6cbd);
			}
		}
		break;
	case 6: /* Editor: document with text lines. */
		icon_tile_soft(x, y, size, 0xf3f8ff, 0xdceaff);
		{
			int px = x + size / 4;
			int py = y + size / 6;
			int pw = size / 2;
			int ph = size * 2 / 3;
			int r = size / 12;
			int line = size / 22;

			if (line < 1)
				line = 1;
			gui_fill_round_rect(px, py, pw, ph, r, 0xffffff);
			gui_round_rect_outline(px, py, pw, ph, r, 0xb7cde6, 1);
			gfx_fill(px + r, py, pw - r * 2, size / 9, 0x2b8be0);
			for (int i = 0; i < 3; i++)
				gfx_fill(px + size / 14, py + size / 5 + i * size / 8,
					 pw - size / 7, line, 0x6b8fb8);
		}
		break;
	case 7: /* Viewer: landscape photo card. */
		icon_tile_soft(x, y, size, 0xf1fbf5, 0xd8f0e3);
		{
			int px = x + size / 6;
			int py = y + size / 4;
			int pw = size * 2 / 3;
			int ph = size / 2;
			int r = size / 12;
			int cx0 = px + pw * 3 / 4;
			int cy0 = py + ph / 3;
			int cr = size / 14;
			int mr = size / 12;

			gui_fill_round_rect(px, py, pw, ph, r, 0xa9dcff);
			gui_fill_round_rect(px + pw / 16, py + ph / 2,
					    pw / 2, ph / 2, r, 0x5cb87a);
			gui_fill_round_rect(px + pw / 2, py + ph * 2 / 5,
					    pw / 2 - pw / 16, ph * 3 / 5, r,
					    0x2e9e80);
			gui_fill_circle(cx0, cy0, cr, 0xffd166);
			gui_round_rect_outline(px, py, pw, ph, r, 0xb8d8cf, 1);
			(void)mr;
		}
		break;
	case 8: /* Packages: purple parcel. */
		icon_tile_soft(x, y, size, 0xf8f3ff, 0xe8dcff);
		{
			int px = x + size / 4;
			int py = y + size / 4;
			int pw = size / 2;
			int ph = size / 2;
			int r = size / 10;

			gui_vertical_gradient_round(px, py, pw, ph, r,
						    0x8b5cd6, 0x6a3fb5);
			gfx_fill(px + pw / 2 - size / 18, py, size / 9,
				 ph / 2, 0xd9c6ff);
			gfx_fill(px, py + ph / 5, pw, size / 18, 0xb79aeb);
		}
		break;
	case 9: /* Calculator: display and key grid. */
		icon_tile_soft(x, y, size, 0xf5f7fb, 0xdfe6f0);
		{
			int px = x + size / 4;
			int py = y + size / 6;
			int pw = size / 2;
			int ph = size * 2 / 3;
			int r = size / 10;
			int kr = size / 16;

			gui_fill_round_rect(px, py, pw, ph, r, 0xffffff);
			gui_round_rect_outline(px, py, pw, ph, r, 0xb9c7d9, 1);
			gui_fill_round_rect(px + size / 20, py + size / 20,
					    pw - size / 10, size / 6, kr,
					    0x0f6cbd);
			for (int rr = 0; rr < 2; rr++)
				for (int col = 0; col < 2; col++)
					gui_fill_round_rect(
						px + size / 20 + col * (pw / 2 - size / 28),
						py + size * 3 / 10 + rr * size / 7,
						pw / 4 - size / 40, size / 10,
						kr, 0x8fa3bd);
		}
		break;
	case 10: /* Power: Fluent power symbol. */
		icon_tile_soft(x, y, size, 0xfff4f4, 0xffdede);
		{
			int cr = size * 30 / 100;

			icon_power_glyph(cx, cy, size, 0xc83b3b, size / 3);
			(void)cr;
		}
		break;
	default:
		break;
	}
}

void draw_wallpaper(void)
{
	wallpaper_draw();
}

void draw_desktop_icons(void)
{
	int i;

	for (i = 0; i < APP_COUNT; i++) {
		int col = i / 6;
		int row = i % 6;
		int ty = ICON_Y + row * ICON_TILE_H;
		int tx = ICON_X + col * (ICON_TILE_W + gui_scale_px(8));
		const char *label = gui_app_name(i);
		int tw = gfx_text_width_size(label, FONT_PX_CAPTION);
		int lx = tx + (ICON_TILE_W - tw) / 2;
		int ly = ty + ICON_ART + gui_scale_px(8);
		int hover = (gui_hover_zone == 1 && gui_hover_app == i &&
			     gui_hover_anim > 0);
		int hover_p = gui_hover_progress();
		int art = ICON_ART + (hover ? gui_scale_px(4 * hover_p / 100) : 0);
		int ax = tx + (ICON_TILE_W - art) / 2;
		int ay = ty - (hover ? gui_scale_px(2 * hover_p / 100) : 0);

		if (hover) {
			int a = 20 * hover_p / 100;

			gui_blend_round_rect(tx + gui_scale_px(4),
					     ty - gui_scale_px(3),
					     ICON_TILE_W - gui_scale_px(8),
					     ICON_ART + gui_scale_px(32),
					     START_RADIUS,
					     gui_theme_hover_tint(), a);
			gui_top_highlight(tx + gui_scale_px(12),
					  ty - gui_scale_px(3),
					  ICON_TILE_W - gui_scale_px(24),
					  gui_scale_px(10), a);
		}

		gui_draw_shadow(ax, ay, art, art, gui_scale_px(8),
				gui_scale_px(4), 48);
		draw_app_icon(i, ax, ay, art);
		gfx_text_size_transparent(lx + 1, ly + 1, label,
					  gui_theme_wall_shadow(), FONT_PX_CAPTION);
		gfx_text_size_transparent(lx, ly, label,
					  gui_theme_wall_text(), FONT_PX_CAPTION);
	}
}
