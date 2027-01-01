// SPDX-License-Identifier: GPL-2.0
#include <ironos/io/gfx.h>
#include <ironos/io/gui.h>
#include <ironos/io/locale.h>
#include <ironos/io/locale-data.h>
#include <ironos/io/net.h>
#include <ironos/io/string.h>
#include <ironos/io/time.h>
#include <ironos/io/types.h>
#include <ironos/io/print.h>

#include "gui-settings.h"

#define ROW_H	gui_scale_px(62)
#define ROW_HDR	gui_scale_px(28)
#define GAP	gui_scale_px(12)
#define BASE_Y	(gui_settings_content_y() - gui_set.content_scroll)

static int tlx(void) { return gui_settings_content_x(); }
static int tlw(void) { return gui_settings_content_w(); }

static int logical_y(int y)
{
	return y - gui_settings_content_y() + gui_set.content_scroll;
}

static void group_lines(int x, int y, int w, int rows, int row_h)
{
	for (int i = 1; i < rows; i++)
		gfx_blend_fill(x + gui_scale_px(14), y + i * row_h,
			       w - gui_scale_px(28), 1, gui_theme_divider(), 170);
}

static void draw_dt_clock_card(int x, int y, int w, int h, int base)
{
	struct io_rtc t;
	char big[32], d1[48], d2[64], tz[128];
	int zh = gui_language_zh();
	struct iron_settings *s = gui_cfg();

	draw_settings_card(x, y, w, h);
	if (io_locale_local_rtc(&t) < 0)
		return;
	io_locale_format_long_time(&t, big, sizeof(big));
	gfx_text_bold_size_transparent(x + gui_scale_px(18),
				       y + gui_scale_px(10), big,
				       gui_theme_text(), FONT_PX_SUBTITLE);
	io_locale_format_long_date(&t, d2, sizeof(d2));
	snprintf(big, sizeof(big), "%s  %s", d2,
		 io_locale_day_name(io_locale_weekday(&t), zh));
	(void)d1;
	gfx_text_size_transparent(x + gui_scale_px(18),
				  y + gui_scale_px(38), big,
				  gui_theme_muted(), FONT_PX_CAPTION);
	io_locale_tz_label(s->timezone_index, zh, tz, sizeof(tz));
	int tw = gfx_text_width_size(tz, FONT_PX_CAPTION);
	if (tw < w - gui_scale_px(36))
		gfx_text_size_transparent(x + w - tw - gui_scale_px(18),
					  y + gui_scale_px(h - 24), tz,
					  gui_theme_muted(), FONT_PX_CAPTION);
	(void)base;
}

static void format_sync_time(const struct iron_settings *s, char *buf,
			     size_t n, int zh)
{
	struct io_rtc t;
	char d[48], tm[32];

	if (!s->last_sync_unix) {
		snprintf(buf, n, "%s", gui_l("Never synchronized", "从未同步"));
		return;
	}
	io_locale_unix_to_local((long)s->last_sync_unix, &t);
	io_locale_format_short_date(&t, d, sizeof(d));
	io_locale_format_short_time(&t, tm, sizeof(tm));
	snprintf(buf, n, "%s %s", d, tm);
}

static const char *extra_cal_label(int val, int zh)
{
	if (val == 1)
		return gui_l("Chinese (Lunar)", "简体中文(农历)");
	if (val == 2)
		return "UTC";
	return gui_l("None", "无");
}

/* ---------- Launcher for manual date/time dialog ---------- */

static void try_open_manual(void)
{
	struct iron_settings *s = gui_cfg();
	int zh = gui_language_zh();

	if (s->auto_time) {
		settings_notify(gui_l("Turn off Set time automatically before changing the clock", "请先关闭“自动设置时间”再手动更改"));
		return;
	}
	settings_open_manual();
}

/* ---------------- Time & language overview ---------------- */

void paint_set_time_lang(const struct window *w)
{
	int x = tlx(), wd = tlw(), b = BASE_Y;
	int zh = gui_language_zh();
	struct iron_settings *s = gui_cfg();
	struct io_rtc t;
	char val[128];
	int y;

	(void)w;
	y = b;
	draw_settings_section_label(x + 4, y + 6, gui_l("Date & time", "日期和时间"));
	y += ROW_HDR;
	draw_settings_card(x, y, wd, ROW_H);
	if (io_locale_local_rtc(&t) == 0) {
		io_locale_format_short_date(&t, val, sizeof(val));
		char tm[24];

		io_locale_format_short_time(&t, tm, sizeof(tm));
		snprintf(val + strlen(val), sizeof(val) - strlen(val), "  %s", tm);
	} else {
		val[0] = '\0';
	}
	draw_settings_link_row(x, y, wd, ROW_H, gui_l("Date & time", "日期和时间"),
			       gui_l("Time zone, clock sync and taskbar calendar", "时区、时钟同步与任务栏日历"),
			       val, settings_in_rect(cursor_x, cursor_y, x, y, wd, ROW_H));
	y += ROW_H + GAP;

	draw_settings_section_label(x + 4, y + 6, gui_l("Language & region", "语言和区域"));
	y += ROW_HDR;
	draw_settings_card(x, y, wd, ROW_H * 3);
	{
		char rn[80];

		io_locale_region_label(s->region_index, zh, rn, sizeof(rn));
		draw_settings_link_row(x, y, wd, ROW_H, gui_l("Language", "语言"),
				       gui_l("Display language, preferred languages and formats", "显示语言、首选语言和区域格式"),
				       zh ? settings_lang_name(s->language_index, 1) :
				       settings_lang_name(s->language_index, 0),
				       settings_in_rect(cursor_x, cursor_y, x, y, wd, ROW_H));
		draw_settings_link_row(x, y + ROW_H, wd, ROW_H,
				       gui_l("Region", "区域"), rn,
				       settings_region_format_name(s, zh),
				       settings_in_rect(cursor_x, cursor_y, x, y + ROW_H, wd, ROW_H));
		draw_settings_link_row(x, y + ROW_H * 2, wd, ROW_H,
				       gui_l("Keyboard", "键盘"),
				       gui_l("English (United States) - US keyboard", "中文(简体) - 美式键盘"),
				       0, settings_in_rect(cursor_x, cursor_y, x, y + ROW_H * 2, wd, ROW_H));
		group_lines(x, y, wd, 3, ROW_H);
	}
	y += ROW_H * 3 + GAP;

	draw_settings_section_label(x + 4, y + 6, gui_l("Related settings", "相关设置"));
	y += ROW_HDR;
	int lh = gui_scale_px(56);

	draw_settings_card(x, y, wd, lh * 3);
	draw_settings_link_row(x, y, wd, lh, gui_l("Administrative language settings", "管理语言设置"),
			       0, 0, settings_in_rect(cursor_x, cursor_y, x, y, wd, lh));
	draw_settings_link_row(x, y + lh, wd, lh,
			       gui_l("Date, time & regional format settings", "日期、时间和区域格式设置"),
			       0, 0, settings_in_rect(cursor_x, cursor_y, x, y + lh, wd, lh));
	draw_settings_link_row(x, y + lh * 2, wd, lh,
			       gui_l("Additional date, time & regional settings", "其他日期、时间和区域设置"),
			       0, 0, settings_in_rect(cursor_x, cursor_y, x, y + lh * 2, wd, lh));
	group_lines(x, y, wd, 3, lh);
}

int click_set_time_lang(int x, int y)
{
	int cx = tlx(), cw = tlw();
	int ly = logical_y(y);
	int y0 = ROW_HDR;
	int lh = gui_scale_px(56);
	struct iron_settings *s = gui_cfg();

	if (x < cx || x >= cx + cw)
		return 0;
	if (settings_in_rect(x, ly, cx, y0, cw, ROW_H)) {
		settings_goto(PAGE_DATE_TIME);
		return 1;
	}
	y0 += ROW_H + GAP + ROW_HDR;
	if (ly >= y0 && ly < y0 + ROW_H * 3) {
		int row = (ly - y0) / ROW_H;

		if (row == 0)
			settings_goto(PAGE_LANGUAGE);
		else if (row == 1)
			settings_goto(PAGE_REGION);
		else
			settings_goto(PAGE_LANG_KEYBOARD);
		return 1;
	}
	y0 += ROW_H * 3 + GAP + ROW_HDR;
	if (ly >= y0 && ly < y0 + lh * 3) {
		int row = (ly - y0) / lh;

		if (row == 0)
			settings_goto(PAGE_LANG_MANAGE);
		else if (row == 1)
			settings_goto(PAGE_REGION);
		else
			settings_goto(PAGE_DATE_ADVANCED);
		return 1;
	}
	(void)s;
	return 0;
}

/* ---------------- Date & time page ---------------- */

struct dt_geo {
	int live_lbl, live_y, auto_lbl, auto_y, manual_lbl, manual_y;
	int sync_lbl, sync_y, tz_lbl, tz_y, extra_lbl, extra_y, rel_lbl, rel_y;
};

static void dt_layout(int b, struct dt_geo *g)
{
	int y = b;

	g->live_lbl = y; y += ROW_HDR; g->live_y = y; y += gui_scale_px(86) + GAP;
	g->auto_lbl = y; y += ROW_HDR; g->auto_y = y; y += ROW_H + GAP;
	g->manual_lbl = y; y += ROW_HDR; g->manual_y = y; y += ROW_H + GAP;
	g->sync_lbl = y; y += ROW_HDR; g->sync_y = y; y += gui_scale_px(146) + GAP;
	g->tz_lbl = y; y += ROW_HDR; g->tz_y = y; y += ROW_H * 3 + GAP;
	g->extra_lbl = y; y += ROW_HDR; g->extra_y = y; y += ROW_H + GAP;
	g->rel_lbl = y; y += ROW_HDR; g->rel_y = y;
}

void paint_set_date_time(const struct window *w)
{
	int x = tlx(), wd = tlw(), b = BASE_Y;
	int zh = gui_language_zh();
	struct iron_settings *s = gui_cfg();
	struct dt_geo g;
	char buf[128];
	int bh = gui_scale_px(30);

	(void)w;
	dt_layout(b, &g);
	draw_settings_section_label(x + 4, g.live_lbl + 6, gui_l("Current date and time", "当前日期和时间"));
	draw_dt_clock_card(x, g.live_y, wd, gui_scale_px(86), b);

	draw_settings_section_label(x + 4, g.auto_lbl + 6, gui_l("Set time automatically", "自动设置时间"));
	draw_settings_card(x, g.auto_y, wd, ROW_H);
	draw_settings_toggle_row(x, g.auto_y, wd, ROW_H, gui_l("Set time automatically", "自动设置时间"),
				 gui_l("Keep the clock accurate using Internet time servers", "联网时通过 Internet 时间服务器校准时钟"),
				 s->auto_time, settings_in_rect(cursor_x, cursor_y, x, g.auto_y, wd, ROW_H));

	draw_settings_section_label(x + 4, g.manual_lbl + 6, gui_l("Set date and time manually", "手动设置日期和时间"));
	draw_settings_card(x, g.manual_y, wd, ROW_H);
	{
		struct io_rtc t;
		char v[80] = "";

		if (io_locale_local_rtc(&t) == 0) {
			io_locale_format_short_date(&t, v, sizeof(v));
			char tm[24];

			io_locale_format_short_time(&t, tm, sizeof(tm));
			snprintf(v + strlen(v), sizeof(v) - strlen(v), " %s", tm);
		}
		gfx_text_size_transparent(x + gui_scale_px(16), g.manual_y + gui_scale_px(10),
					  gui_l("Set date and time manually", "手动设置日期和时间"),
					  gui_theme_text(), FONT_PX_BODY);
		gfx_text_size_transparent(x + gui_scale_px(16), g.manual_y + gui_scale_px(30),
					  v, gui_theme_muted(), FONT_PX_CAPTION);
		draw_settings_button(x + wd - gui_scale_px(16 + 76), g.manual_y + (ROW_H - bh) / 2,
				     gui_scale_px(76), bh, gui_l("Change", "更改"), 0,
				     settings_in_rect(cursor_x, cursor_y,
						      x + wd - gui_scale_px(92),
						      g.manual_y + (ROW_H - bh) / 2,
						      gui_scale_px(76), bh));
	}

	draw_settings_section_label(x + 4, g.sync_lbl + 6, gui_l("Synchronize your clock", "同步时钟"));
	{
		int sh = gui_scale_px(146);

		draw_settings_card(x, g.sync_y, wd, sh);
		format_sync_time(s, buf, sizeof(buf), zh);
		gfx_text_size_transparent(x + gui_scale_px(16), g.sync_y + gui_scale_px(14),
					  gui_l("Last successful time synchronization", "上次成功同步时间"),
					  gui_theme_muted(), FONT_PX_CAPTION);
		{
			int vw = gfx_text_width_size(buf, FONT_PX_CAPTION);

			gfx_text_size_transparent(x + wd - vw - gui_scale_px(16),
						  g.sync_y + gui_scale_px(14), buf,
						  gui_theme_text(), FONT_PX_CAPTION);
		}
		gfx_text_size_transparent(x + gui_scale_px(16), g.sync_y + gui_scale_px(42),
					  gui_l("Time server", "时间服务器"),
					  gui_theme_muted(), FONT_PX_CAPTION);
		{
			const char *srv = "time.windows.com";
			int vw = gfx_text_width_size(srv, FONT_PX_CAPTION);

			gfx_text_size_transparent(x + wd - vw - gui_scale_px(16),
						  g.sync_y + gui_scale_px(42), srv,
						  gui_theme_text(), FONT_PX_CAPTION);
		}
		int bw = gui_scale_px(104);
		int by = g.sync_y + sh - bh - gui_scale_px(14);

		draw_settings_button(x + gui_scale_px(16), by, bw, bh,
				     gui_l("Change settings...", "更改设置..."), 0,
				     settings_in_rect(cursor_x, cursor_y, x + gui_scale_px(16), by, bw, bh));
		int sw = gui_scale_px(92);
		draw_settings_button(x + wd - sw - gui_scale_px(16), by, sw, bh,
				     gui_l("Sync now", "立即同步"), 1,
				     settings_in_rect(cursor_x, cursor_y,
						      x + wd - sw - gui_scale_px(16), by, sw, bh));
	}

	draw_settings_section_label(x + 4, g.tz_lbl + 6, gui_l("Time zone", "时区"));
	draw_settings_card(x, g.tz_y, wd, ROW_H * 3);
	{
		char tz[128];

		io_locale_tz_label(s->timezone_index, zh, tz, sizeof(tz));
		draw_settings_link_row(x, g.tz_y, wd, ROW_H, gui_l("Time zone", "时区"),
				       gui_l("Select your time zone", "选择所在的时区"), tz,
				       settings_in_rect(cursor_x, cursor_y, x, g.tz_y, wd, ROW_H));
		draw_settings_toggle_row(x, g.tz_y + ROW_H, wd, ROW_H,
					 gui_l("Set time zone automatically", "自动设置时区"),
					 gui_l("Determine the time zone from your location", "根据网络位置选择时区"),
					 s->auto_timezone,
					 settings_in_rect(cursor_x, cursor_y, x, g.tz_y + ROW_H, wd, ROW_H));
		draw_settings_toggle_row(x, g.tz_y + ROW_H * 2, wd, ROW_H,
					 gui_l("Adjust for daylight saving time automatically", "自动调整为夏令时"),
					 gui_l("Automatically switch clocks where DST applies", "在实行夏令时的地区自动切换"),
					 s->dst_auto,
					 settings_in_rect(cursor_x, cursor_y, x, g.tz_y + ROW_H * 2, wd, ROW_H));
		group_lines(x, g.tz_y, wd, 3, ROW_H);
	}

	draw_settings_section_label(x + 4, g.extra_lbl + 6,
				    gui_l("Show additional calendars in the taskbar", "在任务栏中显示其他日历"));
	draw_settings_card(x, g.extra_y, wd, ROW_H);
	draw_settings_link_row(x, g.extra_y, wd, ROW_H,
			       gui_l("Show additional calendars in the taskbar", "在任务栏中显示其他日历"),
			       gui_l("Display the Chinese lunar calendar or UTC", "可选择显示农历或 UTC 时间"),
			       extra_cal_label(s->extra_calendar, zh),
			       settings_in_rect(cursor_x, cursor_y, x, g.extra_y, wd, ROW_H));

	draw_settings_section_label(x + 4, g.rel_lbl + 6, gui_l("Related settings", "相关设置"));
	int lh = gui_scale_px(56);

	draw_settings_card(x, g.rel_y, wd, lh * 2);
	draw_settings_link_row(x, g.rel_y, wd, lh,
			       gui_l("Additional date, time & regional settings", "其他日期、时间和区域设置"),
			       0, 0, settings_in_rect(cursor_x, cursor_y, x, g.rel_y, wd, lh));
	draw_settings_link_row(x, g.rel_y + lh, wd, lh,
			       gui_l("Date and Time properties", "日期和时间属性"),
			       0, 0, settings_in_rect(cursor_x, cursor_y, x, g.rel_y + lh, wd, lh));
	group_lines(x, g.rel_y, wd, 2, lh);
}

int click_set_date_time(int x, int y)
{
	int cx = tlx(), cw = tlw();
	int ly = logical_y(y) - BASE_Y + (gui_settings_content_y() - gui_set.content_scroll);
	struct dt_geo g;
	int zh = gui_language_zh();
	int bh = gui_scale_px(30);
	int sh = gui_scale_px(146);

	(void)zh;
	/* dt_layout expects base coordinates; use logical relative base 0. */
	dt_layout(0, &g);
	ly = logical_y(y);
	if (x < cx || x >= cx + cw)
		return 0;
	if (settings_in_rect(x, ly, cx, g.live_y, cw, gui_scale_px(86))) {
		gui_set.sub_tab = 0;
		settings_goto(PAGE_DATE_ADVANCED);
		return 1;
	}
	if (settings_in_rect(x, ly, cx, g.auto_y, cw, ROW_H)) {
		struct iron_settings *s = gui_cfg();

		s->auto_time = s->auto_time ? 0 : 1;
		gui_settings_commit();
		if (s->auto_time)
			settings_sync_ntp();
		return 1;
	}
	{
		int bx = cx + cw - gui_scale_px(92);
		int by = g.manual_y + (ROW_H - bh) / 2;

		if (settings_in_rect(x, ly, bx, by, gui_scale_px(76), bh)) {
			try_open_manual();
			return 1;
		}
	}
	{
		int bw = gui_scale_px(104);
		int by = g.sync_y + sh - bh - gui_scale_px(14);

		if (settings_in_rect(x, ly, cx + gui_scale_px(16), by, bw, bh)) {
			gui_set.sub_tab = 2;
			settings_goto(PAGE_DATE_ADVANCED);
			return 1;
		}
		int sw = gui_scale_px(92);

		if (settings_in_rect(x, ly, cx + cw - sw - gui_scale_px(16), by, sw, bh)) {
			settings_sync_ntp();
			return 1;
		}
	}
	if (settings_in_rect(x, ly, cx, g.tz_y, cw, ROW_H)) {
		settings_open_overlay(OV_TIMEZONE);
		return 1;
	}
	if (settings_in_rect(x, ly, cx, g.tz_y + ROW_H, cw, ROW_H)) {
		struct iron_settings *s = gui_cfg();

		s->auto_timezone = s->auto_timezone ? 0 : 1;
		if (s->auto_timezone)
			s->timezone_index = (u16)io_locale_region_tz(s->region_index);
		gui_settings_commit();
		return 1;
	}
	if (settings_in_rect(x, ly, cx, g.tz_y + ROW_H * 2, cw, ROW_H)) {
		struct iron_settings *s = gui_cfg();

		s->dst_auto = s->dst_auto ? 0 : 1;
		gui_settings_commit();
		return 1;
	}
	if (settings_in_rect(x, ly, cx, g.extra_y, cw, ROW_H)) {
		settings_open_overlay(OV_EXTRA_CAL);
		return 1;
	}
	{
		int lh = gui_scale_px(56);

		if (settings_in_rect(x, ly, cx, g.rel_y, cw, lh) ||
		    settings_in_rect(x, ly, cx, g.rel_y + lh, cw, lh)) {
			settings_goto(PAGE_DATE_ADVANCED);
			return 1;
		}
	}
	return 0;
}

/* ---------------- Region page ---------------- */

struct rg_geo {
	int r_lbl, r_y, f_lbl, f_y, d_lbl, d_y, rel_lbl, rel_y;
};

static void rg_layout(int b, struct rg_geo *g)
{
	int y = b;

	g->r_lbl = y; y += ROW_HDR; g->r_y = y; y += ROW_H + GAP;
	g->f_lbl = y; y += ROW_HDR; g->f_y = y; y += ROW_H + GAP;
	g->d_lbl = y; y += ROW_HDR; g->d_y = y; y += gui_scale_px(232) + GAP;
	g->rel_lbl = y; y += ROW_HDR; g->rel_y = y;
}

void paint_set_region(const struct window *w)
{
	int x = tlx(), wd = tlw(), b = BASE_Y;
	int zh = gui_language_zh();
	struct iron_settings *s = gui_cfg();
	struct rg_geo g;
	struct io_rtc t;
	char val[160], buf[80];
	int lh = gui_scale_px(56);

	(void)w;
	rg_layout(b, &g);
	io_locale_local_rtc(&t);

	draw_settings_section_label(x + 4, g.r_lbl + 6, gui_l("Country or region", "国家或地区"));
	draw_settings_card(x, g.r_y, wd, ROW_H);
	io_locale_region_label(s->region_index, zh, val, sizeof(val));
	draw_settings_link_row(x, g.r_y, wd, ROW_H, gui_l("Country or region", "国家或地区"),
			       gui_l("Choosing a country matches its time zone and format", "选择后将匹配对应的时区和格式"),
			       val, settings_in_rect(cursor_x, cursor_y, x, g.r_y, wd, ROW_H));

	draw_settings_section_label(x + 4, g.f_lbl + 6, gui_l("Regional format", "区域格式"));
	draw_settings_card(x, g.f_y, wd, ROW_H);
	snprintf(val, sizeof(val), "%s: %s", gui_l("Recommended", "推荐"),
		 settings_region_format_name(s, zh));
	draw_settings_link_row(x, g.f_y, wd, ROW_H, gui_l("Regional format", "区域格式"),
			       gui_l("Format used for dates, times and numbers", "系统用于显示日期、时间和数字的格式"),
			       val, settings_in_rect(cursor_x, cursor_y, x, g.f_y, wd, ROW_H));

	draw_settings_section_label(x + 4, g.d_lbl + 6, gui_l("Regional format data", "区域格式数据"));
	draw_settings_card(x, g.d_y, wd, gui_scale_px(232));
	{
		struct io_rtc now;
		char sd[48], ld[64], st[32], lt[32];

		io_locale_local_rtc(&now);
		io_locale_format_short_date(&now, sd, sizeof(sd));
		io_locale_format_long_date(&now, ld, sizeof(ld));
		io_locale_format_short_time(&now, st, sizeof(st));
		io_locale_format_long_time(&now, lt, sizeof(lt));
		const char *labels[6] = {
			gui_l("Calendar", "日历"),
			gui_l("First day of week", "一周的第一天"),
			gui_l("Short date", "短日期"),
			gui_l("Long date", "长日期"),
			gui_l("Short time", "短时间"),
			gui_l("Long time", "长时间")
		};
		const char *vals[6] = {
			gui_l("Gregorian calendar", "公历"),
			s->first_day == 0 ? (gui_l("Sunday", "星期日")) : (gui_l("Monday", "星期一")),
			sd, ld, st, lt
		};

		for (int i = 0; i < 6; i++) {
			int ly = g.d_y + gui_scale_px(14) + i * gui_scale_px(29);

			gfx_text_size_transparent(x + gui_scale_px(18), ly, labels[i],
						  gui_theme_muted(), FONT_PX_CAPTION);
			gfx_text_size_transparent(x + gui_scale_px(170), ly, vals[i],
						  gui_theme_text(), FONT_PX_CAPTION);
		}
		int bw = gui_scale_px(128), bh = gui_scale_px(30);
		int bx = x + wd - bw - gui_scale_px(16);
		int by = g.d_y + gui_scale_px(232) - bh - gui_scale_px(12);

		draw_settings_button(bx, by, bw, bh, gui_l("Change formats", "更改数据格式"), 0,
				     settings_in_rect(cursor_x, cursor_y, bx, by, bw, bh));
	}

	draw_settings_section_label(x + 4, g.rel_lbl + 6, gui_l("Related settings", "相关设置"));
	draw_settings_card(x, g.rel_y, wd, lh * 3);
	draw_settings_link_row(x, g.rel_y, wd, lh,
			       gui_l("Additional date, time & regional settings", "其他日期、时间和区域设置"),
			       0, 0, settings_in_rect(cursor_x, cursor_y, x, g.rel_y, wd, lh));
	draw_settings_link_row(x, g.rel_y + lh, wd, lh,
			       gui_l("Administrative language settings", "管理语言设置"),
			       0, 0, settings_in_rect(cursor_x, cursor_y, x, g.rel_y + lh, wd, lh));
	draw_settings_link_row(x, g.rel_y + lh * 2, wd, lh,
			       gui_l("Region properties (Formats/Administrative)", "区域属性（格式/管理）"),
			       0, 0, settings_in_rect(cursor_x, cursor_y, x, g.rel_y + lh * 2, wd, lh));
	group_lines(x, g.rel_y, wd, 3, lh);
	(void)buf;
}

int click_set_region(int x, int y)
{
	int cx = tlx(), cw = tlw();
	int ly = logical_y(y);
	struct rg_geo g;
	int lh = gui_scale_px(56);

	rg_layout(0, &g);
	if (x < cx || x >= cx + cw)
		return 0;
	if (settings_in_rect(x, ly, cx, g.r_y, cw, ROW_H)) {
		settings_open_overlay(OV_REGION);
		return 1;
	}
	if (settings_in_rect(x, ly, cx, g.f_y, cw, ROW_H)) {
		settings_open_overlay(OV_REGION_FORMAT);
		return 1;
	}
	{
		int bw = gui_scale_px(128), bh = gui_scale_px(30);
		int bx = cx + cw - bw - gui_scale_px(16);
		int by = g.d_y + gui_scale_px(232) - bh - gui_scale_px(12);

		if (settings_in_rect(x, ly, bx, by, bw, bh)) {
			settings_goto(PAGE_DATE_CUSTOM);
			return 1;
		}
	}
	if (ly >= g.rel_y && ly < g.rel_y + lh * 3) {
		int row = (ly - g.rel_y) / lh;

		if (row == 0)
			settings_goto(PAGE_DATE_ADVANCED);
		else if (row == 1)
			settings_goto(PAGE_LANG_MANAGE);
		else
			settings_goto(PAGE_DATE_CUSTOM);
		return 1;
	}
	return 0;
}

/* ---------------- Region properties: Formats dialog ---------------- */

static int fr_row_y(int i, int top)
{
	return top + ROW_HDR + i * gui_scale_px(54);
}

void paint_set_date_custom(const struct window *w)
{
	int x = tlx(), wd = tlw(), b = BASE_Y;
	int zh = gui_language_zh();
	struct iron_settings *s = gui_cfg();
	int tab_y = b;
	int y;
	char val[80];

	(void)w;
	draw_settings_card(x, tab_y, wd, gui_scale_px(36));
	draw_settings_button(x + gui_scale_px(6), tab_y + gui_scale_px(4),
			     gui_scale_px(96), gui_scale_px(28),
			     gui_l("Formats", "格式(F)"), gui_set.sub_tab == 0, 0);
	draw_settings_button(x + gui_scale_px(108), tab_y + gui_scale_px(4),
			     gui_scale_px(96), gui_scale_px(28),
			     gui_l("Administrative", "管理"), gui_set.sub_tab == 1, 0);
	if (gui_set.sub_tab == 1) {
		int lh = gui_scale_px(56);
		int yy = tab_y + gui_scale_px(50);

		draw_settings_section_label(x + 4, yy, gui_l("Regional administration", "区域管理"));
		yy += ROW_HDR;
		draw_settings_card(x, yy, wd, lh * 3);
		draw_settings_link_row(x, yy, wd, lh,
				       gui_l("Change country or region", "更改国家或地区"),
				       gui_l("Return to Region to choose a country", "返回到区域页面选择国家"),
				       0, settings_in_rect(cursor_x, cursor_y, x, yy, wd, lh));
		draw_settings_link_row(x, yy + lh, wd, lh,
				       gui_l("Copy settings...", "复制设置..."),
				       gui_l("Copy formats to welcome screen and system accounts", "将当前格式复制给欢迎屏幕和系统帐户"),
				       0, settings_in_rect(cursor_x, cursor_y, x, yy + lh, wd, lh));
		draw_settings_link_row(x, yy + lh * 2, wd, lh,
				       gui_l("Change language preferences", "更改语言首选项"),
				       0, 0, settings_in_rect(cursor_x, cursor_y, x, yy + lh * 2, wd, lh));
		group_lines(x, yy, wd, 3, lh);
		return;
	}
	y = tab_y + gui_scale_px(48);
	draw_settings_section_label(x + 4, y + 4, gui_l("Format", "格式(F)"));
	y += ROW_HDR;
	draw_settings_card(x, y, wd, gui_scale_px(54) * 5);
	{
		struct io_rtc t;
		char v[80];

		io_locale_local_rtc(&t);
		for (int i = 0; i < 5; i++) {
			int ry = y + i * gui_scale_px(54);
			const char *labels[5] = {
				gui_l("Short date", "短日期"), gui_l("Long date", "长日期"),
				gui_l("Short time", "短时间"), gui_l("Long time", "长时间"),
				gui_l("First day of week", "一周的第一天")
			};
			if (i == 0) io_locale_format_short_date(&t, v, sizeof(v));
			else if (i == 1) io_locale_format_long_date(&t, v, sizeof(v));
			else if (i == 2) io_locale_format_short_time(&t, v, sizeof(v));
			else if (i == 3) io_locale_format_long_time(&t, v, sizeof(v));
			else snprintf(v, sizeof(v), "%s", s->first_day == 0 ?
				      (gui_l("Sunday", "星期日")) : (gui_l("Monday", "星期一")));
			draw_settings_link_row(x, ry, wd, gui_scale_px(54),
					       labels[i], 0, v,
					       settings_in_rect(cursor_x, cursor_y, x, ry, wd, gui_scale_px(54)));
		}
		group_lines(x, y, wd, 5, gui_scale_px(54));
	}
	y += gui_scale_px(54) * 5 + GAP;
	{
		struct io_rtc t;
		char a[48], b2[64], c[32], d[32];
		int ey = y;

		io_locale_local_rtc(&t);
		io_locale_format_short_date(&t, a, sizeof(a));
		io_locale_format_long_date(&t, b2, sizeof(b2));
		io_locale_format_short_time(&t, c, sizeof(c));
		io_locale_format_long_time(&t, d, sizeof(d));
		draw_settings_card(x, ey, wd, gui_scale_px(150));
		gfx_text_bold_size_transparent(x + gui_scale_px(16), ey + gui_scale_px(12),
					       gui_l("Examples", "示例"), gui_theme_text(),
					       FONT_PX_BODY);
		gfx_text_size_transparent(x + gui_scale_px(16), ey + gui_scale_px(42),
					  a, gui_theme_text(), FONT_PX_CAPTION);
		gfx_text_size_transparent(x + gui_scale_px(16), ey + gui_scale_px(66),
					  b2, gui_theme_text(), FONT_PX_CAPTION);
		gfx_text_size_transparent(x + gui_scale_px(16), ey + gui_scale_px(90),
					  c, gui_theme_text(), FONT_PX_CAPTION);
		gfx_text_size_transparent(x + gui_scale_px(16), ey + gui_scale_px(114),
					  d, gui_theme_text(), FONT_PX_CAPTION);
		y = ey + gui_scale_px(162);
	}
	int bh = gui_scale_px(32);
	draw_settings_button(x, y, gui_scale_px(150), bh,
			     gui_l("Reset to recommended", "重置为推荐格式"), 0,
			     settings_in_rect(cursor_x, cursor_y, x, y, gui_scale_px(150), bh));
	draw_settings_button(x + wd - gui_scale_px(84), y, gui_scale_px(84), bh,
			     gui_l("OK", "确定"), 1,
			     settings_in_rect(cursor_x, cursor_y, x + wd - gui_scale_px(84), y, gui_scale_px(84), bh));
	(void)val;
}

int click_set_date_custom(int x, int wy)
{
	int cx = tlx(), cw = tlw(), b = 0;
	int ly = logical_y(wy);

	if (x < cx || x >= cx + cw)
		return 0;
	if (ly >= b && ly < b + gui_scale_px(36)) {
		if (x >= cx + gui_scale_px(6) && x < cx + gui_scale_px(6) + gui_scale_px(96))
			gui_set.sub_tab = 0;
		else if (x >= cx + gui_scale_px(108) &&
			 x < cx + gui_scale_px(108) + gui_scale_px(96))
			gui_set.sub_tab = 1;
		gui_mark_dirty();
		return 1;
	}
	if (gui_set.sub_tab == 1) {
		int yy = b + gui_scale_px(50) + ROW_HDR;
		int lh = gui_scale_px(56);

		if (ly >= yy && ly < yy + lh * 3) {
			int row = (ly - yy) / lh;

			if (row == 0)
				settings_goto(PAGE_REGION);
			else if (row == 1)
				settings_notify(gui_l("Formats copied to system accounts", "格式设置已复制到系统帐户"));
			else
				settings_goto(PAGE_LANGUAGE);
			return 1;
		}
		return 0;
	}
	int fy = b + gui_scale_px(48) + ROW_HDR;
	if (ly >= fy && ly < fy + gui_scale_px(54) * 5) {
		int row = (ly - fy) / gui_scale_px(54);

		if (row == 0) settings_open_overlay(OV_SHORT_DATE);
		else if (row == 1) settings_open_overlay(OV_LONG_DATE);
		else if (row == 2) settings_open_overlay(OV_SHORT_TIME);
		else if (row == 3) settings_open_overlay(OV_LONG_TIME);
		else settings_open_overlay(OV_FIRST_DAY);
		return 1;
	}
	int ey = fy + gui_scale_px(54) * 5 + GAP + gui_scale_px(162);
	int bh = gui_scale_px(32);
	if (settings_in_rect(x, ly, cx, ey, gui_scale_px(150), bh)) {
		struct iron_settings *s = gui_cfg();

		settings_region_apply_recommended(s, s->region_index);
		gui_settings_commit();
		settings_notify(gui_l("Recommended formats restored", "已恢复推荐格式"));
		return 1;
	}
	if (settings_in_rect(x, ly, cx + cw - gui_scale_px(84), ey, gui_scale_px(84), bh)) {
		settings_goto(PAGE_REGION);
		return 1;
	}
	return 0;
}

/* ---------------- Date and Time properties (3 tabs) ---------------- */

void paint_set_date_advanced(const struct window *w)
{
	int x = tlx(), wd = tlw(), b = BASE_Y;
	int zh = gui_language_zh();
	struct iron_settings *s = gui_cfg();
	int tw = gui_scale_px(132);
	const char *tabs[3] = {
		gui_l("Date & Time", "日期和时间"),
		gui_l("Additional Clocks", "附加时钟"),
		gui_l("Internet Time", "Internet 时间")
	};
	int y;

	(void)w;
	for (int i = 0; i < 3; i++) {
		int tx = x + i * (tw + gui_scale_px(4));

		draw_settings_button(tx, b, tw, gui_scale_px(34), tabs[i],
				     gui_set.sub_tab == i, 0);
	}
	y = b + gui_scale_px(48);
	if (gui_set.sub_tab == 0) {
		draw_dt_clock_card(x, y, wd, gui_scale_px(96), b);
		y += gui_scale_px(108);
		int lh = gui_scale_px(56);

		draw_settings_card(x, y, wd, lh * 2);
		char tz[128];

		io_locale_tz_label(s->timezone_index, zh, tz, sizeof(tz));
		draw_settings_link_row(x, y, wd, lh, gui_l("Time zone", "时区"), 0, tz,
				       settings_in_rect(cursor_x, cursor_y, x, y, wd, lh));
		draw_settings_link_row(x, y + lh, wd, lh, gui_l("Calendar", "日历"),
				       gui_l("Gregorian calendar", "公历"), 0,
				       settings_in_rect(cursor_x, cursor_y, x, y + lh, wd, lh));
		group_lines(x, y, wd, 2, lh);
		y += lh * 2 + GAP;
		int bh = gui_scale_px(32);

		draw_settings_button(x, y, gui_scale_px(170), bh,
				     gui_l("Change date and time...", "更改日期和时间..."), 0,
				     settings_in_rect(cursor_x, cursor_y, x, y, gui_scale_px(170), bh));
		draw_settings_button(x + wd - gui_scale_px(106), y, gui_scale_px(106), bh,
				     gui_l("Sync now", "立即同步"), 1,
				     settings_in_rect(cursor_x, cursor_y, x + wd - gui_scale_px(106), y, gui_scale_px(106), bh));
	} else if (gui_set.sub_tab == 1) {
		int lh = gui_scale_px(56);
		char val[80];

		draw_settings_card(x, y, wd, lh);
		draw_settings_link_row(x, y, wd, lh,
				       gui_l("Show additional calendar in taskbar", "在任务栏中显示其他日历"),
				       gui_l("Display a second calendar in the taskbar", "在任务栏时钟旁显示第二个日历"),
				       extra_cal_label(s->extra_calendar, zh),
				       settings_in_rect(cursor_x, cursor_y, x, y, wd, lh));
		y += lh + GAP;
		draw_settings_card(x, y, wd, gui_scale_px(140));
		struct io_rtc utc, loc;
		char tm[32], dt[48];

		io_rtc_read(&utc);
		io_locale_local_rtc(&loc);
		snprintf(val, sizeof(val), "%s", gui_l("Additional clock preview", "附加时钟预览"));
		gfx_text_bold_size_transparent(x + gui_scale_px(16), y + gui_scale_px(12),
					       val, gui_theme_text(), FONT_PX_BODY);
		io_locale_format_long_time(&loc, tm, sizeof(tm));
		io_locale_format_short_date(&loc, dt, sizeof(dt));
		snprintf(val, sizeof(val), "%s  %s  %s", gui_l("Local", "本地"), dt, tm);
		gfx_text_size_transparent(x + gui_scale_px(16), y + gui_scale_px(48),
					  val, gui_theme_text(), FONT_PX_CAPTION);
		io_locale_format_utc(&utc, dt, sizeof(dt));
		snprintf(val, sizeof(val), "UTC  %s", dt);
		gfx_text_size_transparent(x + gui_scale_px(16), y + gui_scale_px(78),
					  val, gui_theme_muted(), FONT_PX_CAPTION);
	} else {
		draw_settings_card(x, y, wd, gui_scale_px(220));
		gfx_text_size_transparent(x + gui_scale_px(18), y + gui_scale_px(16),
					  gui_l("This computer is set to synchronize automatically with an Internet time server.", "此计算机设置为自动与 Internet 时间服务器同步。"),
					  gui_theme_text(), FONT_PX_CAPTION);
		gfx_text_size_transparent(x + gui_scale_px(18), y + gui_scale_px(50),
					  gui_l("Server", "服务器"), gui_theme_muted(), FONT_PX_CAPTION);
		gfx_text_size_transparent(x + gui_scale_px(150), y + gui_scale_px(50),
					  "time.windows.com", gui_theme_text(), FONT_PX_CAPTION);
		char last[96];

		format_sync_time(s, last, sizeof(last), zh);
		gfx_text_size_transparent(x + gui_scale_px(18), y + gui_scale_px(80),
					  gui_l("Last successful sync", "上次成功同步时间"),
					  gui_theme_muted(), FONT_PX_CAPTION);
		gfx_text_size_transparent(x + gui_scale_px(150), y + gui_scale_px(80),
					  last, gui_theme_text(), FONT_PX_CAPTION);
		int bh = gui_scale_px(32);

		draw_settings_button(x + gui_scale_px(18), y + gui_scale_px(172),
				     gui_scale_px(128), bh,
				     gui_l("Change settings...", "更改设置(C)..."), 0,
				     settings_in_rect(cursor_x, cursor_y,
						      x + gui_scale_px(18),
						      y + gui_scale_px(172),
						      gui_scale_px(128), bh));
		draw_settings_button(x + wd - gui_scale_px(112), y + gui_scale_px(172),
				     gui_scale_px(96), bh,
				     gui_l("Sync now", "立即同步"), 1,
				     settings_in_rect(cursor_x, cursor_y,
						      x + wd - gui_scale_px(112),
						      y + gui_scale_px(172),
						      gui_scale_px(96), bh));
	}
}

int click_set_date_advanced(int x, int y)
{
	int cx = tlx(), cw = tlw();
	int ly = logical_y(y);
	int tw = gui_scale_px(132);

	if (x < cx || x >= cx + cw)
		return 0;
	if (ly >= 0 && ly < gui_scale_px(34)) {
		for (int i = 0; i < 3; i++) {
			int tx = cx + i * (tw + gui_scale_px(4));

			if (x >= tx && x < tx + tw) {
				gui_set.sub_tab = i;
				gui_mark_dirty();
				return 1;
			}
		}
		return 1;
	}
	int b = gui_scale_px(48);
	if (gui_set.sub_tab == 0) {
		int lh = gui_scale_px(56);
		int yy = b + gui_scale_px(108);

		if (ly >= yy && ly < yy + lh) {
			settings_open_overlay(OV_TIMEZONE);
			return 1;
		}
		yy += lh * 2 + GAP;
		int bh = gui_scale_px(32);
		if (settings_in_rect(x, ly, cx, yy, gui_scale_px(170), bh)) {
			try_open_manual();
			return 1;
		}
		if (settings_in_rect(x, ly, cx + cw - gui_scale_px(106), yy, gui_scale_px(106), bh)) {
			settings_sync_ntp();
			return 1;
		}
	} else if (gui_set.sub_tab == 1) {
		int lh = gui_scale_px(56);

		if (ly >= b && ly < b + lh) {
			settings_open_overlay(OV_EXTRA_CAL);
			return 1;
		}
	} else {
		int bh = gui_scale_px(32);
		int yy = b + gui_scale_px(220);
		if (settings_in_rect(x, ly, cx + gui_scale_px(18), yy - bh - gui_scale_px(16),
				     gui_scale_px(128), bh) ||
		    settings_in_rect(x, ly, cx + cw - gui_scale_px(112), yy - bh - gui_scale_px(16),
				     gui_scale_px(96), bh)) {
			struct iron_settings *s = gui_cfg();

			s->auto_time = 1;
			gui_settings_commit();
			settings_sync_ntp();
			return 1;
		}
	}
	return 0;
}
