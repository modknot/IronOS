// SPDX-License-Identifier: GPL-2.0

#include <ironos/io/gfx.h>
#include <ironos/io/locale.h>
#include <ironos/io/print.h>
#include <ironos/io/string.h>
#include <ironos/io/time.h>
#include <ironos/io/persist.h>
#include <ironos/io/locale-data.h>
#include <ironos/io/types.h>

#include "gui.h"
#include "gui-settings.h"

#define TB_BG       gui_theme_layer()
#define TB_TEXT     gui_theme_text()
#define TB_MUTED    gui_theme_muted()

static int tb_gap1(void) { return gui_scale_px(4); }
static int tb_gap2(void) { return gui_scale_px(8); }

int gui_taskbar_start_x(void)
{
	int w = (int)gfx_width();
	int total = TB_START_W + tb_gap1() + TB_SEARCH_W + tb_gap2() +
		    APP_COUNT * TB_PIN_STEP;

	return (w - total) / 2;
}

int gui_taskbar_search_x(void)
{
	return gui_taskbar_start_x() + TB_START_W + tb_gap1();
}

int gui_taskbar_pin_x(int i)
{
	return gui_taskbar_search_x() + TB_SEARCH_W + tb_gap2() +
	       i * TB_PIN_STEP;
}

int gui_start_panel_x(void)
{
	return ((int)gfx_width() - START_W) / 2;
}

int gui_start_panel_top(void)
{
	int h = (int)gfx_height();
	int anim = gui_start_progress();

	return h - TASKBAR_H - START_H - START_GAP +
	       (100 - anim) * gui_scale_px(12) / 100;
}

int gui_start_tile_rect(int idx, int *x, int *y, int *w, int *h)
{
	int px = gui_start_panel_x();
	int top = gui_start_panel_top();
	int tw = gui_scale_px(116);
	int th = gui_scale_px(86);
	int gap_x = gui_scale_px(8);
	int gap_y = gui_scale_px(4);
	int grid_w = 4 * tw + 3 * gap_x;
	int gx = px + (START_W - grid_w) / 2;
	int gy = top + gui_scale_px(108);

	if (idx >= 0 && idx <= APP_COUNT) {
		int col = idx % 4;
		int row = idx / 4;

		if (x) *x = gx + col * (tw + gap_x);
		if (y) *y = gy + row * (th + gap_y);
		if (w) *w = tw;
		if (h) *h = th;
		return 1;
	}
	if (idx >= APP_COUNT + 1 && idx <= APP_COUNT + 3) {
		int k = idx - (APP_COUNT + 1);
		int rx = px + gui_scale_px(24);
		int rw = START_W - gui_scale_px(48);

		if (x) *x = rx;
		if (y) *y = top + gui_scale_px(404) + k * gui_scale_px(42);
		if (w) *w = rw;
		if (h) *h = gui_scale_px(38);
		return 1;
	}
	return 0;
}

static void draw_logo(int x, int y, int s)
{
	int d = gui_scale_px(2);
	int h = s / 2 - d / 2 + 1;
	int r = gui_scale_px(2);
	int dark = gui_theme_is_dark();

	gui_fill_round_rect(x, y, h, h, r, dark ? 0x7ad8ff : 0x50b4f0);
	gui_fill_round_rect(x + h + d, y, h, h, r, dark ? 0x4cc2ff : 0x1a8fe0);
	gui_fill_round_rect(x, y + h + d, h, h, r, dark ? 0x2ea7ee : 0x0078d4);
	gui_fill_round_rect(x + h + d, y + h + d, h, h, r, dark ? 0x1585cf : 0x005a9e);
}

static int tray_sqrt(int v)
{
	int x = 0;

	if (v <= 0)
		return 0;
	while ((x + 1) * (x + 1) <= v)
		x++;
	return x;
}

static void tray_arc(int cx, int cy, int r, u32 c)
{
	for (int dy = -r * 3 / 4; dy <= r * 3 / 4; dy++) {
		int dx = tray_sqrt(r * r - dy * dy);

		if (dx > 2) {
			gfx_pixel(cx + dx, cy + dy, c);
			if (r >= 8)
				gfx_pixel(cx + dx - 1, cy + dy, c);
		}
	}
}

static void draw_tray_icons(int y, int right)
{
	int x = right - gui_scale_px(86);
	u32 c = TB_MUTED;

	/* Network: three ascending rounded signal bars. */
	for (int i = 0; i < 3; i++) {
		int bh = gui_scale_px(5 + i * 4);
		int bw = gui_scale_px(4);

		gui_fill_round_rect(x + i * gui_scale_px(6),
				    y + gui_scale_px(29) - bh, bw, bh,
				    bw / 2, c);
	}

	/* Volume: speaker cone plus two right-facing sound arcs. */
	x += gui_scale_px(26);
	gui_fill_round_rect(x, y + gui_scale_px(20), gui_scale_px(5),
			    gui_scale_px(8), gui_scale_px(2), c);
	for (int row = 0; row < gui_scale_px(12); row++) {
		int w = row < gui_scale_px(6) ? row + gui_scale_px(2) :
			gui_scale_px(14) - row;

		if (w > 0)
			gfx_fill(x + gui_scale_px(4), y + gui_scale_px(18) + row,
				 w, 1, c);
	}
	tray_arc(x + gui_scale_px(13), y + gui_scale_px(24),
		 gui_scale_px(6), c);
	tray_arc(x + gui_scale_px(13), y + gui_scale_px(24),
		 gui_scale_px(10), c);
}

static void format_taskbar_clock(char *tbuf, size_t tn, char *dbuf, size_t dn,
				 char *ebuf, size_t en)
{
	struct io_rtc t;
	int zh = gui_language_zh();
	struct iron_settings *s = gui_cfg();

	tbuf[0] = dbuf[0] = ebuf[0] = '\0';
	if (io_locale_local_rtc(&t) == 0) {
		io_locale_format_short_time(&t, tbuf, tn);
		io_locale_format_short_date(&t, dbuf, dn);
		if (s->extra_calendar == IO_EXTRA_CAL_LUNAR) {
			io_locale_format_lunar(&t, ebuf, en);
		} else if (s->extra_calendar == IO_EXTRA_CAL_UTC) {
			t.sec = t.sec;
			char u[64];
			struct io_rtc utc;

			if (io_rtc_read(&utc) == 0) {
				io_locale_format_utc(&utc, u, sizeof(u));
				/* Strip trailing " UTC" to keep taskbar compact. */
				char *sp = strstr(u, " UTC");

				if (sp)
					*sp = '\0';
				snprintf(ebuf, en, "UTC %s", u);
			}
		}
	} else {
		u32 up = (u32)io_uptime_seconds();

		snprintf(tbuf, tn, "%02u:%02u", up / 3600, (up / 60) % 60);
		snprintf(dbuf, dn, "%s", gui_l("uptime", "运行时间"));
	}
}

void draw_taskbar(void)
{
	int w = (int)gfx_width();
	int h = (int)gfx_height();
	int y = h - TASKBAR_H;
	char timebuf[24], datebuf[48], extrabuf[64];
	int i;

	/* Translucent acrylic taskbar across the bottom edge. */
	gfx_blur_area(0, y, w, TASKBAR_H, 0);
	gui_draw_shadow(0, y, w, TASKBAR_H, 0, gui_scale_px(8), 50);
	gui_blend_round_rect(0, y, w, TASKBAR_H, 0, TB_BG, 238);
	gui_acrylic_noise(0, y, w, TASKBAR_H, 0, 4);
	gfx_blend_fill(0, y, w, 1, gui_theme_is_dark() ? 0xffffff : 0x000000,
		       gui_theme_is_dark() ? 22 : 18);
	gui_top_highlight(0, y, w, 0, 20);

	/* Start button: centered Windows 11 four-pane logo. */
	{
		int sx = gui_taskbar_start_x();
		int hover = cursor_x >= sx && cursor_x < sx + TB_START_W &&
			    cursor_y >= y + gui_scale_px(4) &&
			    cursor_y < y + gui_scale_px(44);

		if (gui_start_open || hover)
			gui_blend_round_rect(sx, y + gui_scale_px(4),
					     TB_START_W, gui_scale_px(40),
					     RADIUS_SM,
					     gui_theme_is_dark() ? 0xffffff : 0x000000,
					     hover ? 16 : 10);
		draw_logo(sx + (TB_START_W - gui_scale_px(16)) / 2,
			  y + (TASKBAR_H - gui_scale_px(16)) / 2,
			  gui_scale_px(16));
	}

	/* Search pill. */
	{
		int sx = gui_taskbar_search_x();
		int sy = y + gui_scale_px(8);
		int sh = gui_scale_px(32);

		gui_fill_round_rect(sx, sy, TB_SEARCH_W, sh, sh / 2,
				    gui_theme_card());
		gui_round_rect_outline(sx, sy, TB_SEARCH_W, sh, sh / 2,
				       gui_theme_stroke(), 1);
		gui_circle_outline(sx + gui_scale_px(16), sy + gui_scale_px(15),
				   gui_scale_px(5), TB_MUTED);
		gfx_fill(sx + gui_scale_px(20), sy + gui_scale_px(19),
			 gui_scale_px(4), gui_scale_px(2), TB_MUTED);
		gfx_text_size_transparent(sx + gui_scale_px(30),
					  sy + (sh - font_line_height(FONT_PX_CAPTION)) / 2,
					  gui_l("Search", "搜索"), TB_MUTED,
					  FONT_PX_CAPTION);
	}

	/* Pinned application buttons. */
	for (i = 0; i < APP_COUNT; i++) {
		struct window *win = gui_apps[i].win;
		int ax = gui_taskbar_pin_x(i);
		int hover = (gui_hover_zone == 2 && gui_hover_app == i &&
			     gui_hover_anim > 0);
		int hover_p = gui_hover_progress();
		int art = gui_scale_px(26) +
			  (hover ? gui_scale_px(2 * hover_p / 100) : 0);
		int running = win->visible;
		int active = running && win == top_win;

		if (hover || active)
			gui_blend_round_rect(ax, y + gui_scale_px(5), TB_PIN_W,
					     gui_scale_px(38), RADIUS_SM,
					     gui_theme_is_dark() ? 0xffffff : 0x000000,
					     active ? 30 : (hover ? 22 : 12));
		draw_app_icon(i, ax + (TB_PIN_W - art) / 2,
			      y + (TASKBAR_H - art) / 2, art);
		if (running) {
			int bw = active ? gui_scale_px(18) : gui_scale_px(8);

			gui_fill_round_rect(ax + (TB_PIN_W - bw) / 2,
					    y + TASKBAR_H - gui_scale_px(4),
					    bw, gui_scale_px(3),
					    gui_scale_px(2),
					    active ? COL_ACCENT : gui_theme_muted());
		}
	}

	draw_tray_icons(y, w - gui_scale_px(124));
	draw_notify_bell(y, w);

	format_taskbar_clock(timebuf, sizeof(timebuf), datebuf,
			     sizeof(datebuf), extrabuf, sizeof(extrabuf));
	{
		int tw = gfx_text_width_size(timebuf, FONT_PX_BODY);
		int dw = gfx_text_width_size(datebuf, FONT_PX_CAPTION);
		int ew = extrabuf[0] ?
			 gfx_text_width_size(extrabuf, FONT_PX_CAPTION) : 0;
		int maxw = tw > dw ? tw : dw;

		if (ew > maxw)
			maxw = ew;
		int tx = w - maxw - gui_scale_px(14);

		if (extrabuf[0]) {
			gfx_text_size_transparent(tx + (maxw - tw) / 2,
						  y + gui_scale_px(5), timebuf,
						  TB_TEXT, FONT_PX_BODY);
			gfx_text_size_transparent(tx + (maxw - dw) / 2,
						  y + gui_scale_px(18), datebuf,
						  TB_MUTED, FONT_PX_CAPTION);
			gfx_text_size_transparent(tx + (maxw - ew) / 2,
						  y + gui_scale_px(32), extrabuf,
						  TB_MUTED, FONT_PX_CAPTION);
		} else {
			gfx_text_size_transparent(tx + (maxw - tw) / 2,
						  y + gui_scale_px(8), timebuf,
						  TB_TEXT, FONT_PX_BODY);
			gfx_text_size_transparent(tx + (maxw - dw) / 2,
						  y + gui_scale_px(25), datebuf,
						  TB_MUTED, FONT_PX_CAPTION);
		}
	}
}
