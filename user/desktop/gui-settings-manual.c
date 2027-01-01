// SPDX-License-Identifier: GPL-2.0
#include <ironos/io/gfx.h>
#include <ironos/io/gui.h>
#include <ironos/io/locale.h>
#include <ironos/io/locale-data.h>
#include <ironos/io/string.h>
#include <ironos/io/time.h>
#include <ironos/io/types.h>
#include <ironos/io/print.h>

#include "gui-settings.h"

#define MD_W	440
#define MD_H	398

static int md_days_in_month(int y, int m)
{
	static const u8 d[] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };

	if (m == 2 && ((y % 4 == 0 && y % 100 != 0) || y % 400 == 0))
		return 29;
	if (m < 1 || m > 12)
		return 30;
	return d[m - 1];
}

void settings_open_manual(void)
{
	struct io_rtc t;

	if (io_locale_local_rtc(&t) < 0)
		return;
	gui_set.manual_vals[0] = t.year;
	gui_set.manual_vals[1] = t.month;
	gui_set.manual_vals[2] = t.day;
	gui_set.manual_vals[3] = t.hour;
	gui_set.manual_vals[4] = t.min;
	gui_set.manual_vals[5] = t.sec;
	gui_set.manual_field = 0;
	gui_set.manual_open = 1;
	gui_mark_dirty();
}

void settings_close_manual(void)
{
	gui_set.manual_open = 0;
	gui_mark_dirty();
}

void settings_manual_adjust(int field, int delta)
{
	int *v = gui_set.manual_vals;

	if (field < 0 || field > 5)
		return;
	switch (field) {
	case 0:
		v[0] += delta;
		if (v[0] < 1970) v[0] = 1970;
		if (v[0] > 2099) v[0] = 2099;
		break;
	case 1:
		v[1] += delta;
		if (v[1] < 1) v[1] = 12;
		if (v[1] > 12) v[1] = 1;
		break;
	case 2: {
		int dim = md_days_in_month(v[0], v[1]);

		v[2] += delta;
		if (v[2] < 1) v[2] = dim;
		if (v[2] > dim) v[2] = 1;
		break;
	}
	case 3:
		v[3] = (v[3] + delta + 24) % 24;
		break;
	case 4:
		v[4] = (v[4] + delta + 60) % 60;
		break;
	default:
		v[5] = (v[5] + delta + 60) % 60;
		break;
	}
	if (gui_set.manual_vals[2] > md_days_in_month(gui_set.manual_vals[0], gui_set.manual_vals[1]))
		gui_set.manual_vals[2] = md_days_in_month(gui_set.manual_vals[0], gui_set.manual_vals[1]);
	gui_mark_dirty();
}

static void md_panel_rect(int *px, int *py, int *pw, int *ph)
{
	*px = set_win.x + (set_win.w - gui_scale_px(MD_W)) / 2;
	*py = set_win.y + TITLE_H + (set_win.h - TITLE_H - gui_scale_px(MD_H)) / 2;
	*pw = gui_scale_px(MD_W);
	*ph = gui_scale_px(MD_H);
}

static int md_field_y(int py, int i)
{
	return py + gui_scale_px(58) + i * gui_scale_px(38);
}

void settings_manual_draw(const struct window *w)
{
	int px, py, pw, ph;
	int zh = gui_language_zh();
	const char *labels[6] = {
		gui_l("Year", "年"), gui_l("Month", "月"), gui_l("Day", "日"),
		gui_l("Hour", "时"), gui_l("Minute", "分"), gui_l("Second", "秒")
	};
	const char *suffix[6] = { "", "", "", "", "", "" };
	int vals[6];
	char buf[32];

	md_panel_rect(&px, &py, &pw, &ph);
	gui_blend_round_rect(w->x + 1, w->y + TITLE_H, w->w - 2,
			     w->h - TITLE_H - 1, WIN_RADIUS - 1, 0x000000, 110);
	gui_draw_shadow(px, py, pw, ph, WIN_RADIUS, gui_scale_px(18), 130);
	gui_fill_round_rect(px, py, pw, ph, WIN_RADIUS, gui_theme_card());
	gui_round_rect_outline(px, py, pw, ph, WIN_RADIUS, gui_theme_stroke(), 1);
	gfx_text_bold_size_transparent(px + gui_scale_px(20), py + gui_scale_px(14),
				       gui_l("Set date and time manually", "手动设置日期和时间"),
				       gui_theme_text(), FONT_PX_SUBTITLE);
	gfx_text_size_transparent(px + gui_scale_px(20), py + gui_scale_px(38),
				  gui_l("Set time automatically is off; adjust the fields below", "自动设置时间已关闭，可调整下面的字段"),
				  gui_theme_muted(), FONT_PX_CAPTION);
	for (int i = 0; i < 6; i++)
		vals[i] = gui_set.manual_vals[i];
	for (int i = 0; i < 6; i++) {
		int fy = md_field_y(py, i);
		int sel = gui_set.manual_field == i;
		int bx1 = px + pw - gui_scale_px(118);
		int bx2 = px + pw - gui_scale_px(46);

		if (sel)
			gui_blend_round_rect(px + gui_scale_px(12), fy - gui_scale_px(2),
					     pw - gui_scale_px(24), gui_scale_px(34),
					     FLUENT_RADIUS_CONTROL, COL_ACCENT, 24);
		gfx_text_size_transparent(px + gui_scale_px(22),
					  fy + gui_scale_px(7), labels[i],
					  gui_theme_text(), FONT_PX_BODY);
		switch (i) {
		case 0: snprintf(buf, sizeof(buf), "%04d", vals[0]); break;
		case 1: case 2: snprintf(buf, sizeof(buf), "%02d", vals[i]); break;
		default: snprintf(buf, sizeof(buf), "%02d%s", vals[i], suffix[i]); break;
		}
		{
			int tw = gfx_text_width_size(buf, FONT_PX_BODY);

			gfx_text_size_transparent(bx1 + gui_scale_px(56) - tw / 2,
						  fy + gui_scale_px(7), buf,
						  gui_theme_text(), FONT_PX_BODY);
		}
		draw_settings_button(bx1, fy, gui_scale_px(28), gui_scale_px(28), "-", 0, 0);
		draw_settings_button(bx2, fy, gui_scale_px(28), gui_scale_px(28), "+", 0, 0);
	}
	{
		int bh = gui_scale_px(32);
		int by = py + ph - bh - gui_scale_px(18);
		int sw = gui_scale_px(88);

		draw_settings_button(px + pw - sw * 2 - gui_scale_px(28), by, sw, bh,
				     gui_l("Cancel", "取消"), 0, 0);
		draw_settings_button(px + pw - sw - gui_scale_px(18), by, sw, bh,
				     gui_l("Save", "保存"), 1, 0);
	}
}

int settings_manual_click(int x, int y)
{
	int px, py, pw, ph;
	int zh = gui_language_zh();

	md_panel_rect(&px, &py, &pw, &ph);
	if (!settings_in_rect(x, y, px, py, pw, ph)) {
		settings_close_manual();
		return 1;
	}
	for (int i = 0; i < 6; i++) {
		int fy = md_field_y(py, i);
		int bx1 = px + pw - gui_scale_px(118);
		int bx2 = px + pw - gui_scale_px(46);
		int bsz = gui_scale_px(28);

		if (settings_in_rect(x, y, bx1, fy, bsz, bsz)) {
			gui_set.manual_field = i;
			settings_manual_adjust(i, -1);
			return 1;
		}
		if (settings_in_rect(x, y, bx2, fy, bsz, bsz)) {
			gui_set.manual_field = i;
			settings_manual_adjust(i, 1);
			return 1;
		}
		if (y >= fy && y < fy + bsz && x >= px + gui_scale_px(18) && x < bx1) {
			gui_set.manual_field = i;
			gui_mark_dirty();
			return 1;
		}
	}
	{
		int bh = gui_scale_px(32);
		int by = py + ph - bh - gui_scale_px(18);
		int sw = gui_scale_px(88);

		if (settings_in_rect(x, y, px + pw - sw * 2 - gui_scale_px(28), by, sw, bh)) {
			settings_close_manual();
			return 1;
		}
		if (settings_in_rect(x, y, px + pw - sw - gui_scale_px(18), by, sw, bh)) {
			struct io_rtc t;
			long utc;

			t.year = (u16)gui_set.manual_vals[0];
			t.month = (u8)gui_set.manual_vals[1];
			t.day = (u8)gui_set.manual_vals[2];
			t.hour = (u8)gui_set.manual_vals[3];
			t.min = (u8)gui_set.manual_vals[4];
			t.sec = (u8)gui_set.manual_vals[5];
			utc = io_locale_local_to_utc(&t);
			if (io_time_set_unix(utc) < 0) {
				settings_notify(gui_l("Failed to set time: administrator rights required", "设置时间失败：需要管理员权限"));
			} else {
				settings_close_manual();
				gui_settings_commit();
				settings_notify(gui_l("Date and time updated", "日期和时间已更新"));
			}
			return 1;
		}
	}
	return 1;
}

int settings_manual_key(char c)
{
	if (!gui_set.manual_open)
		return 0;
	if (c == 27) {
		settings_close_manual();
		return 1;
	}
	return 1;
}
