/* SPDX-License-Identifier: GPL-2.0 */

#include <ironos/io/gfx.h>
#include <ironos/io/print.h>
#include <ironos/io/time.h>
#include <ironos/io/time.h>
#include <ironos/io/types.h>

#include "gui.h"

#define TB_BG       gui_theme_layer()
#define TB_BG_ACT   gui_theme_card()
#define TB_BORDER   gui_theme_stroke()
#define TB_TEXT     gui_theme_text()
#define TB_MUTED    gui_theme_muted()

static void draw_tray_icons(int y, int right)
{
	int x = right - gui_scale_px(96);
	int i;
	u32 c = TB_MUTED;

	/* Network: three ascending rounded signal bars. */
	for (i = 0; i < 3; i++) {
		int bh = gui_scale_px(5 + i * 5);
		int bw = gui_scale_px(4);

		gui_fill_round_rect(x + i * gui_scale_px(6),
				    y + gui_scale_px(29) - bh, bw, bh,
				    bw / 2, c);
	}

	/* Volume: two soft sound arcs behind a rounded speaker. */
	x += gui_scale_px(28);
	gui_circle_outline(x + gui_scale_px(13), y + gui_scale_px(23),
			   gui_scale_px(6), c);
	gui_circle_outline(x + gui_scale_px(13), y + gui_scale_px(23),
			   gui_scale_px(10), c);
	gui_fill_round_rect(x, y + gui_scale_px(19), gui_scale_px(7),
			    gui_scale_px(8), gui_scale_px(2), c);
	gui_fill_round_rect(x + gui_scale_px(6), y + gui_scale_px(16),
			    gui_scale_px(5), gui_scale_px(14),
			    gui_scale_px(2), c);
}

void draw_taskbar(void)
{
	int w = (int)gfx_width();
	int h = (int)gfx_height();
	int y = h - TASKBAR_H;
	char timebuf[16];
	char datebuf[40];
	int i;

	/* Acrylic task bar: blur the strip, then tint it with translucent glass. */
	gfx_blur_area(0, y, w, TASKBAR_H, gui_scale_px(12));
	gui_draw_shadow(0, y, w, TASKBAR_H, TASKBAR_RADIUS,
			gui_scale_px(9), 85);
	gui_blend_round_top_rect(0, y, w, TASKBAR_H, TASKBAR_RADIUS, TB_BG, 210);
	gui_acrylic_noise(0, y, w, TASKBAR_H, 0, 8);
	gui_blend_round_top_rect(0, y, w, gui_scale_px(10), TASKBAR_RADIUS,
				 gui_theme_is_dark() ? 0x2e2e2e : 0xffffff, 40);
	gui_top_highlight(0, y, w, TASKBAR_RADIUS, 45);

	/* Start button with a smooth four-pane logo. */
	{
		int hover = cursor_x >= TB_START_X &&
			    cursor_x < TB_START_X + TB_START_W &&
			    cursor_y >= y + gui_scale_px(4) &&
			    cursor_y < y + gui_scale_px(44);

		if (gui_start_open || hover)
			gui_blend_round_rect(TB_START_X, y + gui_scale_px(4),
					     TB_START_W, gui_scale_px(40),
					     RADIUS_SM, 0xffffff,
					     gui_start_open ? 32 : 18);
	}
	{
		int lx = TB_START_X + gui_scale_px(11);
		int ly = y + gui_scale_px(13);
		int s = gui_scale_px(8);
		int d = gui_scale_px(2);
		int r = gui_scale_px(3);

		gui_fill_round_rect(lx, ly, s, s, r, 0x8fe0ff);
		gui_fill_round_rect(lx + s + d, ly, s, s, r, 0x60cdff);
		gui_fill_round_rect(lx, ly + s + d, s, s, r, 0x3fb3ed);
		gui_fill_round_rect(lx + s + d, ly + s + d, s, s, r, 0x1f86cb);
	}

	/* Search pill, slightly lighter than the bar. */
	gui_blend_round_rect(TB_SEARCH_X, y + gui_scale_px(8), TB_SEARCH_W,
			     gui_scale_px(32), gui_scale_px(16), 0xffffff, 14);
	gui_round_rect_outline(TB_SEARCH_X, y + gui_scale_px(8), TB_SEARCH_W,
			       gui_scale_px(32), gui_scale_px(16),
			       TB_BORDER, 1);
	gui_circle_outline(TB_SEARCH_X + gui_scale_px(18),
			   y + gui_scale_px(24), gui_scale_px(5), TB_MUTED);
	gfx_blend_fill(TB_SEARCH_X + gui_scale_px(22),
		       y + gui_scale_px(28), gui_scale_px(4),
		       gui_scale_px(2), TB_MUTED, 220);
	gfx_text_size_transparent(TB_SEARCH_X + gui_scale_px(32),
				  y + gui_scale_px(16),
				  gui_l("Search", "搜索"), TB_MUTED,
				  FONT_PX_BODY);

	/* Pinned application buttons with hover elevation. */
	for (i = 0; i < APP_COUNT; i++) {
		struct window *win = gui_apps[i].win;
		int ax = TB_PIN_X + i * TB_PIN_STEP;
		int hover = (gui_hover_zone == 2 && gui_hover_app == i &&
			     gui_hover_anim > 0);
		int hover_p = gui_hover_progress();
		int art = gui_scale_px(28) +
			  (hover ? gui_scale_px(2 * hover_p / 100) : 0);

		if (win->visible && win == top_win)
			gui_blend_round_rect(ax, y + gui_scale_px(6), TB_PIN_W,
					     gui_scale_px(36), RADIUS_SM,
					     0xffffff, 30);
		else if (win->visible)
			gui_blend_round_rect(ax, y + gui_scale_px(6), TB_PIN_W,
					     gui_scale_px(36), RADIUS_SM,
					     0xffffff, 18);
		else if (hover)
			gui_blend_round_rect(ax, y + gui_scale_px(6), TB_PIN_W,
					     gui_scale_px(36), RADIUS_SM,
					     0xffffff, 20);

		draw_app_icon(i, ax + (TB_PIN_W - art) / 2,
			      y + gui_scale_px(10) -
				      (art - gui_scale_px(28)) / 2,
			      art);

		if (win->visible) {
			int bw = TB_PIN_W - (hover ? gui_scale_px(4) :
					    gui_scale_px(16));

			gui_fill_round_rect(ax + (TB_PIN_W - bw) / 2,
					    y + TASKBAR_H - gui_scale_px(4),
					    bw, gui_scale_px(3),
					    gui_scale_px(2),
					    win == top_win ? COL_ACCENT : TB_BORDER);
		}
	}

	draw_tray_icons(y, w - gui_scale_px(100));
	draw_notify_bell(y, w);

	{
		struct io_rtc t;

		if (io_rtc_read(&t) == 0) {
			if (gui_clock_is_24h()) {
				snprintf(timebuf, sizeof(timebuf), "%02u:%02u",
					 t.hour, t.min);
			} else {
				u32 hr = t.hour % 12;

				if (hr == 0)
					hr = 12;
				snprintf(timebuf, sizeof(timebuf), "%02u:%02u %s",
					 (unsigned int)hr, t.min, t.hour < 12 ? "AM" : "PM");
			}
			if (gui_language_zh())
				snprintf(datebuf, sizeof(datebuf), "%04u年%u月%u日",
					 (unsigned int)t.year, t.month, t.day);
			else
				snprintf(datebuf, sizeof(datebuf), "%04u/%u/%u",
					 (unsigned int)t.year, t.month, t.day);
		} else {
			u32 up = (u32)io_uptime_seconds();

			snprintf(timebuf, sizeof(timebuf), "%02u:%02u",
				 up / 3600, (up / 60) % 60);
			snprintf(datebuf, sizeof(datebuf), "%s",
				 gui_l("uptime", "运行时间"));
		}
	}

	{
		int date_w = gfx_text_width_size(datebuf, FONT_PX_CAPTION);
		int time_w = gfx_text_width_size(timebuf, FONT_PX_CAPTION);
		int tx = w - gui_scale_px(12) -
			 (date_w > time_w ? date_w : time_w);

		gfx_text_size_transparent(tx, y + gui_scale_px(7), timebuf,
					  TB_TEXT, FONT_PX_CAPTION);
		gfx_text_size_transparent(tx, y + gui_scale_px(25), datebuf,
					  TB_MUTED, FONT_PX_CAPTION);
	}
}
