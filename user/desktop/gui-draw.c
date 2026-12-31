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
	for (i = 0; i < mark; i++) {
		int px = x + gui_scale_px(12) + i;
		int py = y + gui_scale_px(6) + i;

		gfx_pixel(px, py, 0xf5f5f5);
		gfx_pixel(x + gui_scale_px(19) - i, py, 0xf5f5f5);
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
 * desktop icons.  Every icon is drawn from primitives so no bitmap
 * assets are needed in the kernel image.
 */
static void icon_tile(int x, int y, int size, u32 top, u32 bottom)
{
	int r = size / 5;

	if (r < gui_scale_px(6))
		r = gui_scale_px(6);
	gui_vertical_gradient_round(x, y, size, size, r, top, bottom);
	if (size >= gui_scale_px(24)) {
		gui_round_rect_outline(x, y, size, size, r, 0xffffff, 1);
		gui_blend_round_rect(x + size / 22, y + size / 22,
				     size - size / 11, size / 3, r,
				     0xffffff, 24);
	}
}

void draw_app_icon(int app, int x, int y, int size)
{
	int cx = x + size / 2;
	int cy = y + size / 2;
	int fs = size * 42 / 100;
	int lh;

	if (fs < gui_scale_px(10))
		fs = gui_scale_px(10);
	lh = font_line_height(fs);

	switch (app) {
	case 0: /* Terminal */
		icon_tile(x, y, size, 0x142b42, 0x0a1420);
		{
			int tw = gfx_text_width_size(">_", fs);

			gfx_text_bold_size_transparent(cx - tw / 2,
						       cy - lh / 2 + size / 12,
						       ">_", 0x65e0a0, fs);
		}
		break;
	case 1: /* Files */
		icon_tile(x, y, size, 0x3a3020, 0x241d13);
		{
			int fx = x + size / 5;
			int fy = y + size / 4;
			int fw = size * 3 / 5;
			int fh = size * 2 / 5;
			int r = size / 18;

			if (r < 2)
				r = 2;
			gui_fill_round_rect(fx + size / 16, fy - size / 10,
					    fw / 2, size / 8, r, 0xf3c45c);
			gui_vertical_gradient_round(fx, fy, fw, fh, r,
						    0xf6cb63, 0xd39a31);
			gui_round_rect_outline(fx, fy, fw, fh, r,
					       0xffe29a, 1);
		}
		break;
	case 2: /* System */
		icon_tile(x, y, size, 0x1b4f86, 0x10355d);
		{
			int tw = gfx_text_width_size("i", fs);

			gfx_text_bold_size_transparent(cx - tw / 2,
						       cy - lh / 2 + size / 16,
						       "i", 0xffffff, fs);
		}
		break;
	case 3: /* Clock */
		icon_tile(x, y, size, 0x343a46, 0x1e232c);
		{
			int cr = size * 30 / 100;

			gui_fill_circle(cx, cy, cr, 0xf2f5fa);
			gui_circle_outline(cx, cy, cr, 0xffffff);
			gui_fill_circle(cx, cy, 2, 0x24324a);
			gfx_fill(cx - 1, cy - cr * 2 / 3, 2, cr * 2 / 3,
				 0x24324a);
			gfx_fill(cx, cy - 1, cr * 2 / 3, 2, 0x24324a);
		}
		break;
	case 4: /* Network */
		icon_tile(x, y, size, 0x1b5048, 0x10332f);
		{
			int bw = size / 7;
			int gap = size / 9;
			int base = cy + size / 5;
			int h1 = size / 4;
			int h2 = size / 3;
			int h3 = size / 2;
			int bx = cx - (bw * 3 + gap * 2) / 2;

			gui_fill_round_rect(bx, base - h1, bw, h1, bw / 2,
					    0x6fe3bd);
			gui_fill_round_rect(bx + bw + gap, base - h2, bw, h2,
					    bw / 2, 0x6fe3bd);
			gui_fill_round_rect(bx + (bw + gap) * 2, base - h3, bw,
					    h3, bw / 2, 0xb4f5df);
		}
		break;
	case 5: /* Settings: sliders, not a pixel gear. */
		icon_tile(x, y, size, 0x30333a, 0x1c1f24);
		{
			int lx = x + size / 4;
			int lw = size / 2;
			int ly = y + size / 4;
			int step = size / 5;
			int line = size / 24;
			int knob = size / 10;

			if (line < 1)
				line = 1;
			if (knob < 2)
				knob = 2;
			for (int i = 0; i < 3; i++) {
				int y0 = ly + i * step;
				int cx0 = lx + lw * (i == 1 ? 2 : 1) / 3;

				gui_fill_round_rect(lx, y0, lw, line,
						    line / 2, COL_ACCENT);
				gui_fill_circle(cx0, y0 + line / 2,
						knob, 0xffffff);
			}
		}
		break;
	case 6: /* Editor */
		icon_tile(x, y, size, 0x1f3b5c, 0x122238);
		{
			int px = x + size / 4;
			int py = y + size / 5;
			int pw = size / 2;
			int ph = size * 3 / 5;
			int line = size / 20;

			gfx_fill(px, py, pw, ph, 0xf4f7fb);
			for (int i = 0; i < 4; i++)
				gfx_fill(px + size / 12, py + size / 8 + i * size / 7,
					 pw - size / 6, line, 0x4a6fa5);
		}
		break;
	case 7: /* Viewer */
		icon_tile(x, y, size, 0x1c4a3a, 0x0f2a21);
		{
			int px = x + size / 5;
			int py = y + size / 4;
			int pw = size * 3 / 5;
			int ph = size / 2;

			gfx_fill(px, py, pw, ph, 0x9fd8ff);
			gfx_fill(px, py + ph * 2 / 3, pw, ph / 3, 0x3f8f5a);
			gfx_fill(px + pw / 5, py + ph / 5, size / 8, size / 8, 0xffe27a);
		}
		break;
	case 8: /* Packages */
		icon_tile(x, y, size, 0x4a2a5e, 0x281533);
		{
			int px = x + size / 4;
			int py = y + size / 3;
			int pw = size / 2;
			int ph = size * 2 / 5;

			gfx_fill(px, py, pw, ph, 0xd8c4ff);
			gfx_fill(px, py, pw, size / 12, 0x7d55b8);
			gfx_fill(px + pw / 2 - size / 24, py + size / 8,
				 size / 12, ph - size / 8, 0x7d55b8);
		}
		break;
	case 9: /* Calculator */
		icon_tile(x, y, size, 0x33506a, 0x1b2c3c);
		{
			int px = x + size / 5;
			int py = y + size / 5;
			int pw = size * 3 / 5;
			int ph = size * 3 / 5;

			gfx_fill(px, py, pw, ph, 0xf4f7fb);
			gfx_fill(px + size / 18, py + size / 18, pw - size / 9,
				 size / 7, 0x2a4a68);
			for (int r = 0; r < 3; r++)
				for (int col = 0; col < 3; col++)
					gfx_fill(px + size / 14 + col * size / 6,
						 py + size * 2 / 7 + r * size / 7,
						 size / 9, size / 9, 0x7d8fa3);
		}
		break;
	case 10: /* Power */
		icon_tile(x, y, size, 0x5a2028, 0x381219);
		{
			int cr = size * 28 / 100;

			gui_circle_outline(cx, cy + size / 12, cr, 0xffd6d6);
			gfx_fill(cx - 2, cy - cr - size / 12,
				 4, size / 4 + 3, 0xffd6d6);
			gfx_fill(cx - cr / 2, cy + size / 12, cr, 4,
				 0x5a2028);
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
