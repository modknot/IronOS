// SPDX-License-Identifier: GPL-2.0
#include <ironos/io/gfx.h>
#include <ironos/io/gui.h>
#include <ironos/io/locale.h>
#include <ironos/io/locale-data.h>
#include <ironos/io/string.h>
#include <ironos/io/time.h>
#include <ironos/io/types.h>
#include <ironos/io/print.h>

#include "gui-i18n.h"
#include "gui-settings.h"

#define OV_X_OFF	60
#define OV_Y_OFF	36
#define OV_W		520
#define OV_H		480
#define OV_ITEM_H	34
#define OV_LIST_Y	88
#define OV_LIST_PAD	12

static int overlay_panel_x(void)
{
	return set_win.x + (set_win.w - gui_scale_px(OV_W)) / 2;
}

static int overlay_panel_y(void)
{
	return set_win.y + TITLE_H + gui_scale_px(OV_Y_OFF);
}

static int overlay_item_count(int kind);

static int ov_is_searchable(int kind)
{
	return kind == OV_REGION || kind == OV_TIMEZONE ||
	       kind == OV_LANG_ADD || kind == OV_LANG_DISPLAY ||
	       kind == OV_PAGE_SEARCH;
}

static int ov_list_y(int kind)
{
	return ov_is_searchable(kind) ? OV_LIST_Y : 56;
}

static int overlay_visible_items(void)
{
	int kind = gui_set.overlay;
	int list_h = gui_scale_px(OV_H - ov_list_y(kind) - 12);

	return list_h / gui_scale_px(OV_ITEM_H);
}

static int ov_char_eq(char a, char b)
{
	if (a >= 'A' && a <= 'Z')
		a = (char)(a - 'A' + 'a');
	if (b >= 'A' && b <= 'Z')
		b = (char)(b - 'A' + 'a');
	return a == b;
}

static int ov_text_contains(const char *hay, const char *q)
{
	if (!q || !q[0])
		return 1;
	if (!hay)
		return 0;
	for (int i = 0; hay[i]; i++) {
		int j = 0;

		while (q[j] && hay[i + j] && ov_char_eq(hay[i + j], q[j]))
			j++;
		if (!q[j])
			return 1;
	}
	return 0;
}

static int ov_matches(int kind, int idx)
{
	const char *q = gui_set.overlay_query;
	struct iron_settings *s = gui_cfg();

	if (!q[0] || !ov_is_searchable(kind))
		return 1;
	if (kind == OV_REGION) {
		const struct io_region *r = io_locale_region_at(idx);

		if (!r)
			return 0;
		if (ov_text_contains(r->code, q) || ov_text_contains(r->name_zh, q) ||
		    ov_text_contains(r->name_en, q))
			return 1;
		const struct io_timezone *tz = io_locale_timezone_at(r->tz_index);

		return tz && (ov_text_contains(tz->id, q) ||
			      ov_text_contains(tz->name_zh, q) ||
			      ov_text_contains(tz->name_en, q));
	}
	if (kind == OV_TIMEZONE) {
		const struct io_timezone *tz = io_locale_timezone_at(idx);

		return tz && (ov_text_contains(tz->id, q) ||
			      ov_text_contains(tz->name_zh, q) ||
			      ov_text_contains(tz->name_en, q));
	}
	if (kind == OV_LANG_ADD || kind == OV_LANG_DISPLAY) {
		int id = settings_lang_id_at(idx);
		const char *z = settings_lang_name(id, 1);
		const char *e = settings_lang_name(id, 0);

		return ov_text_contains(z, q) || ov_text_contains(e, q);
	}
	if (kind == OV_PAGE_SEARCH)
		return ov_text_contains(settings_page_title_zh(idx), q) ||
		       ov_text_contains(settings_page_title_en(idx), q);
	(void)s;
	return 1;
}

static int ov_filtered_count(int kind)
{
	int raw = 0;

	switch (kind) {
	case OV_REGION: raw = io_region_count; break;
	case OV_TIMEZONE: raw = io_timezone_count; break;
	case OV_LANG_ADD:
	case OV_LANG_DISPLAY: raw = settings_lang_count(); break;
	case OV_PAGE_SEARCH: raw = PAGE_COUNT; break;
	default: return overlay_item_count(kind);
	}
	if (!gui_set.overlay_query[0])
		return raw;
	int cnt = 0;

	for (int i = 0; i < raw; i++)
		if (ov_matches(kind, i))
			cnt++;
	return cnt;
}

int settings_overlay_count(void)
{
	return ov_filtered_count(gui_set.overlay);
}

int settings_overlay_visible(void)
{
	return overlay_visible_items();
}

static int ov_actual_index(int kind, int pos)
{
	if (pos < 0)
		return -1;
	if (!ov_is_searchable(kind) || !gui_set.overlay_query[0]) {
		return pos < overlay_item_count(kind) ? pos : -1;
	}
	int seen = 0;
	int raw = 0;

	switch (kind) {
	case OV_REGION: raw = io_region_count; break;
	case OV_TIMEZONE: raw = io_timezone_count; break;
	case OV_PAGE_SEARCH: raw = PAGE_COUNT; break;
	default: raw = settings_lang_count(); break;
	}
	for (int i = 0; i < raw; i++) {
		if (!ov_matches(kind, i))
			continue;
		if (seen == pos)
			return i;
		seen++;
	}
	return -1;
}

static int overlay_item_count(int kind)
{
	switch (kind) {
	case OV_REGION:
		return io_region_count;
	case OV_TIMEZONE:
		return io_timezone_count;
	case OV_EXTRA_CAL:
		return 3;
	case OV_LANG_ADD:
	case OV_LANG_DISPLAY:
		return settings_lang_count();
	case OV_REGION_FORMAT:
		return 5;
	case OV_SHORT_DATE:
		return IO_DATE_SHORT_COUNT;
	case OV_LONG_DATE:
		return IO_DATE_LONG_COUNT;
	case OV_SHORT_TIME:
		return IO_TIME_SHORT_COUNT;
	case OV_LONG_TIME:
		return IO_TIME_LONG_COUNT;
	case OV_FIRST_DAY:
		return 2;
	case OV_SLEEP_SCREEN:
	case OV_SLEEP:
		return 8;
	case OV_FOCUS_MODE:
		return 3;
	case OV_PROJECT_MODE:
		return 3;
	case OV_PAGE_SEARCH:
		return PAGE_COUNT;
	default:
		return 0;
	}
}

static const char *overlay_title(int kind)
{
	int zh = gui_language_zh();

	switch (kind) {
	case OV_REGION: return gui_l("Choose a country or region", "选择国家或地区");
	case OV_TIMEZONE: return gui_l("Choose a time zone", "选择时区");
	case OV_EXTRA_CAL: return gui_l("Additional taskbar calendar", "任务栏其他日历");
	case OV_LANG_DISPLAY: return gui_l("Windows display language", "Windows 显示语言");
	case OV_LANG_ADD: return gui_l("Add a language", "添加语言");
	case OV_REGION_FORMAT: return gui_l("Regional format", "区域格式");
	case OV_SHORT_DATE: return gui_l("Short date format", "短日期格式");
	case OV_LONG_DATE: return gui_l("Long date format", "长日期格式");
	case OV_SHORT_TIME: return gui_l("Short time format", "短时间格式");
	case OV_LONG_TIME: return gui_l("Long time format", "长时间格式");
	case OV_FIRST_DAY: return gui_l("First day of week", "一周的第一天");
	case OV_SLEEP_SCREEN: return gui_l("Screen turn-off", "屏幕关闭时间");
	case OV_SLEEP: return gui_l("Sleep after", "睡眠时间");
	case OV_FOCUS_MODE: return gui_l("Focus assist mode", "专注助手模式");
	case OV_PROJECT_MODE: return gui_l("Projecting to this PC", "投影到此电脑");
	case OV_PAGE_SEARCH: return gui_l("Find a setting", "搜索设置");
	default: return "";
	}
}

static const char *overlay_item_label(int kind, int idx, char *buf, size_t n,
				      int *selected)
{
	int zh = gui_language_zh();
	struct iron_settings *s = gui_cfg();

	*selected = 0;
	switch (kind) {
	case OV_REGION: {
		const struct io_region *r = io_locale_region_at(idx);
		char tz[80];

		if (!r)
			return "";
		io_locale_tz_label(r->tz_index, zh, tz, sizeof(tz));
		snprintf(buf, n, "%s (%s)", zh ? r->name_zh : r->name_en, r->code);
		*selected = s->region_index == idx;
		return buf;
	}
	case OV_TIMEZONE:
		io_locale_tz_label(idx, zh, buf, n);
		*selected = s->timezone_index == idx;
		return buf;
	case OV_EXTRA_CAL:
		if (idx == 0)
			return gui_l("None", "不显示其他日历");
		if (idx == 1)
			return gui_l("Chinese (Lunar)", "简体中文(农历)");
		return gui_l("UTC", "UTC 协调世界时");
	case OV_LANG_DISPLAY:
		snprintf(buf, n, "%s", settings_lang_name(settings_lang_id_at(idx), zh));
		*selected = s->language_index == settings_lang_id_at(idx);
		return buf;
	case OV_LANG_ADD: {
		int id = settings_lang_id_at(idx);

		snprintf(buf, n, "%s", settings_lang_name(id, zh));
		*selected = 0;
		return buf;
	}
	case OV_REGION_FORMAT:
		switch (idx) {
		case 0: *selected = 1; return gui_l("Recommended", "推荐");
		case 1: return gui_l("Chinese (yyyy/M/d)", "中文格式 (yyyy/M/d)");
		case 2: return "English (United States)";
		case 3: return "English (United Kingdom)";
		default: return "ISO (yyyy-MM-dd)";
		}
	case OV_SHORT_DATE:
		switch (idx) {
		case 0: *selected = s->date_short == 0; return "yyyy/M/d";
		case 1: *selected = s->date_short == 1; return "yyyy-MM-dd";
		case 2: *selected = s->date_short == 2; return "M/d/yyyy";
		case 3: *selected = s->date_short == 3; return "dd/MM/yyyy";
		default: *selected = s->date_short == 4; return gui_l("yyyy年M月d日", "yyyy年M月d日");
		}
	case OV_LONG_DATE:
		switch (idx) {
		case 0: *selected = s->date_long == 0; return gui_l("yyyy年M月d日", "2027年1月1日");
		case 1: *selected = s->date_long == 1; return "January 1, 2027";
		case 2: *selected = s->date_long == 2; return "2027-01-01";
		default: *selected = s->date_long == 3; return "1 January 2027";
		}
	case OV_SHORT_TIME:
		switch (idx) {
		case 0: *selected = s->time_short == 0; return "H:mm";
		case 1: *selected = s->time_short == 1; return "HH:mm";
		default: *selected = s->time_short == 2; return "h:mm tt";
		}
	case OV_LONG_TIME:
		switch (idx) {
		case 0: *selected = s->time_long == 0; return "H:mm:ss";
		case 1: *selected = s->time_long == 1; return "HH:mm:ss";
		default: *selected = s->time_long == 2; return "h:mm:ss tt";
		}
	case OV_FIRST_DAY:
		*selected = s->first_day == idx;
		return idx == 0 ? (gui_l("Sunday", "星期日")) : (gui_l("Monday", "星期一"));
	case OV_SLEEP_SCREEN:
	case OV_SLEEP: {
		static const u16 mins[8] = { 1, 3, 5, 10, 15, 30, 60, 0 };
		u16 cur = kind == OV_SLEEP_SCREEN ? s->power_screen_min : s->power_sleep_min;

		*selected = cur == mins[idx];
		if (mins[idx] == 0)
			return gui_l("Never", "从不");
		snprintf(buf, n, gui_l("%u minutes", "%u 分钟"), mins[idx]);
		return buf;
	}
	case OV_FOCUS_MODE:
		*selected = s->focus_mode == idx;
		if (idx == 0) return gui_l("Off", "关闭");
		if (idx == 1) return gui_l("Priority only", "仅优先通知");
		return gui_l("Alarms only", "仅闹钟");
	case OV_PROJECT_MODE:
		*selected = s->project_mode == idx;
		if (idx == 0) return gui_l("Always off", "始终关闭");
		if (idx == 1) return gui_l("Ask every time", "首次连接时询问");
		return gui_l("Always allow", "始终允许");
	case OV_PAGE_SEARCH:
		snprintf(buf, n, "%s", gui_l(settings_page_title_en(idx),
			     settings_page_title_zh(idx)));
		*selected = gui_set.page == idx;
		return buf;
	default:
		return "";
	}
}

void settings_open_overlay(int kind)
{
	gui_set.overlay = kind;
	gui_set.overlay_scroll = 0;
	gui_set.overlay_sel = 0;
	gui_set.overlay_query[0] = '\0';
	gui_mark_dirty();
}

void paint_settings_overlay(const struct window *w)
{
	int kind = gui_set.overlay;
	int px, py, pw, ph;
	char title[64];
	char line[160];
	int n = settings_overlay_count();
	int vis = overlay_visible_items();
	int list_y = ov_list_y(kind);
	int zh = gui_language_zh();

	if (!kind)
		return;
	px = overlay_panel_x();
	py = overlay_panel_y();
	pw = gui_scale_px(OV_W);
	ph = gui_scale_px(OV_H);
	/* Dim the settings window behind the modal sheet. */
	gui_blend_round_rect(w->x + 1, w->y + TITLE_H, w->w - 2,
			     w->h - TITLE_H - 1, WIN_RADIUS - 1, 0x000000, 70);
	gui_draw_shadow(px, py, pw, ph, START_RADIUS, gui_scale_px(18), 120);
	gui_fill_round_rect(px, py, pw, ph, START_RADIUS, gui_theme_card());
	gui_round_rect_outline(px, py, pw, ph, START_RADIUS, gui_theme_stroke(), 1);
	snprintf(title, sizeof(title), "%s", overlay_title(kind));
	gfx_text_bold_size_transparent(px + gui_scale_px(20),
				       py + gui_scale_px(14), title,
				       gui_theme_text(), FONT_PX_SUBTITLE);

	if (ov_is_searchable(kind)) {
		int sx = px + gui_scale_px(16);
		int sy = py + gui_scale_px(48);
		int sw = pw - gui_scale_px(32);
		int sh = gui_scale_px(30);

		gui_fill_round_rect(sx, sy, sw, sh, FLUENT_RADIUS_CONTROL,
				    gui_theme_surface());
		gui_round_rect_outline(sx, sy, sw, sh, FLUENT_RADIUS_CONTROL,
				       gui_theme_active_stroke(), 1);
		gui_circle_outline(sx + gui_scale_px(14), sy + gui_scale_px(14),
				   gui_scale_px(5), gui_theme_muted());
		gfx_fill(sx + gui_scale_px(18), sy + gui_scale_px(18),
			 gui_scale_px(5), gui_scale_px(2), gui_theme_muted());
		if (gui_set.overlay_query[0]) {
			char shown[40];

			snprintf(shown, sizeof(shown), "%s|", gui_set.overlay_query);
			gfx_text_size_transparent(sx + gui_scale_px(28),
						  sy + (sh - font_line_height(FONT_PX_BODY)) / 2,
						  shown, gui_theme_text(), FONT_PX_BODY);
		} else {
			gfx_text_size_transparent(sx + gui_scale_px(28),
						  sy + (sh - font_line_height(FONT_PX_CAPTION)) / 2,
						  kind == OV_PAGE_SEARCH ?
						  (gui_l("Search settings (e.g. time, language, storage)", "输入设置名称搜索（如 时间、语言、存储）")) :
						  (gui_l("Type to search (e.g. United, DE, Asia/Shanghai)", "输入英文名称或代码搜索（如 United、DE、Asia/Shanghai）")),
						  gui_theme_muted(), FONT_PX_CAPTION);
		}
	}

	if (gui_set.overlay_scroll > n - vis)
		gui_set.overlay_scroll = n - vis > 0 ? n - vis : 0;
	if (gui_set.overlay_scroll < 0)
		gui_set.overlay_scroll = 0;
	if (gui_set.overlay_sel >= n)
		gui_set.overlay_sel = n > 0 ? n - 1 : 0;
	if (gui_set.overlay_sel < gui_set.overlay_scroll)
		gui_set.overlay_scroll = gui_set.overlay_sel;

	if (n == 0) {
		const char *empty = gui_l("No matching results", "没有匹配的结果");

		gfx_text_size_transparent(px + (pw - gfx_text_width_size(empty, FONT_PX_BODY)) / 2,
					  py + ph / 2, empty,
					  gui_theme_muted(), FONT_PX_BODY);
		return;
	}

	for (int row = 0; row < vis && gui_set.overlay_scroll + row < n; row++) {
		int pos = gui_set.overlay_scroll + row;
		int idx = ov_actual_index(kind, pos);
		int iy = py + gui_scale_px(list_y) + row * gui_scale_px(OV_ITEM_H);
		int ix = px + gui_scale_px(OV_LIST_PAD);
		int iw = pw - gui_scale_px(OV_LIST_PAD * 2);
		int ih = gui_scale_px(OV_ITEM_H) - gui_scale_px(2);
		int sel = 0;
		int hover = settings_in_rect(cursor_x, cursor_y, ix, iy, iw, ih);

		if (idx < 0)
			continue;
		overlay_item_label(kind, idx, line, sizeof(line), &sel);
		if (sel)
			gui_blend_round_rect(ix, iy, iw, ih,
					     FLUENT_RADIUS_CONTROL, COL_ACCENT, 36);
		else if (hover || gui_set.overlay_sel == pos)
			gui_blend_round_rect(ix, iy, iw, ih,
					     FLUENT_RADIUS_CONTROL,
					     gui_theme_is_dark() ? 0xffffff : 0x000000,
					     hover ? 16 : 10);
		if (gui_set.overlay_sel == pos)
			gui_round_rect_outline(ix, iy, iw, ih,
					       FLUENT_RADIUS_CONTROL, COL_ACCENT, 1);
		gfx_text_size_transparent(ix + gui_scale_px(12),
					  iy + (ih - font_line_height(FONT_PX_BODY)) / 2,
					  line, gui_theme_text(), FONT_PX_BODY);
		if (kind == OV_REGION) {
			const struct io_region *r = io_locale_region_at(idx);

			if (r) {
				char off[16];
				int m = io_locale_tz_std_offset(r->tz_index);
				int sgn = m < 0 ? -1 : 1;
				int am = m < 0 ? -m : m;

				snprintf(off, sizeof(off), "UTC%c%02d:%02d",
					 sgn < 0 ? '-' : '+', am / 60, am % 60);
				int tw = gfx_text_width_size(off, FONT_PX_CAPTION);
				gfx_text_size_transparent(ix + iw - tw - gui_scale_px(12),
							  iy + (ih - font_line_height(FONT_PX_CAPTION)) / 2,
							  off, gui_theme_muted(),
							  FONT_PX_CAPTION);
			}
		}
	}
	if (n > vis) {
		int track_x = px + pw - gui_scale_px(8);
		int track_y = py + gui_scale_px(list_y);
		int track_h = ph - gui_scale_px(list_y + 12);
		int thumb_h = track_h * vis / n;

		if (thumb_h < gui_scale_px(20))
			thumb_h = gui_scale_px(20);
		int thumb_y = track_y + (track_h - thumb_h) *
			      gui_set.overlay_scroll / (n - vis > 0 ? n - vis : 1);

		gui_fill_round_rect(track_x, track_y, gui_scale_px(3), track_h,
				    gui_scale_px(2), gui_theme_divider());
		gui_fill_round_rect(track_x, thumb_y, gui_scale_px(3), thumb_h,
				    gui_scale_px(2), gui_theme_muted());
	}
}

static void overlay_apply(int kind, int idx)
{
	struct iron_settings *s = gui_cfg();

	switch (kind) {
	case OV_REGION:
		s->region_index = (u16)idx;
		if (s->auto_timezone)
			s->timezone_index = (u16)io_locale_region_tz(idx);
		settings_region_apply_recommended(s, idx);
		break;
	case OV_TIMEZONE:
		s->timezone_index = (u16)idx;
		s->auto_timezone = 0;
		break;
	case OV_EXTRA_CAL:
		s->extra_calendar = (u8)idx;
		break;
	case OV_LANG_DISPLAY: {
		int id = settings_lang_id_at(idx);

		s->language_index = (u8)id;
		if (!settings_lang_installed(id))
			settings_notify(gui_l("Language pack not installed; text falls back to English", "该语言的界面翻译包尚未安装，文本将回退为英语"));
		else
			settings_notify(gui_l("Display language changed", "显示语言已更改"));
		break;
	}
	case OV_LANG_ADD: {
		int id = settings_lang_id_at(idx);
		int found = 0;

		for (int i = 0; i < s->preferred_lang_count; i++)
			if (s->preferred_langs[i] == id)
				found = 1;
		if (!found && s->preferred_lang_count < GUI_LANG_COUNT) {
			s->preferred_langs[s->preferred_lang_count++] = (u8)id;
			settings_notify(gui_l("Language added", "已添加语言"));
		}
		break;
	}
	case OV_REGION_FORMAT:
		if (idx == 0) {
			settings_region_apply_recommended(s, s->region_index);
		} else if (idx == 1) {
			s->date_short = IO_DATE_SHORT_YMDSLASH;
			s->date_long = IO_DATE_LONG_CN;
			s->time_short = IO_TIME_SHORT_HM;
			s->time_long = IO_TIME_LONG_HMS;
			s->first_day = IO_FIRSTDAY_MONDAY;
			s->clock_24h = 1;
		} else if (idx == 2) {
			s->date_short = IO_DATE_SHORT_MDY;
			s->date_long = IO_DATE_LONG_EN;
			s->time_short = IO_TIME_SHORT_12H;
			s->time_long = IO_TIME_LONG_12H;
			s->first_day = IO_FIRSTDAY_SUNDAY;
			s->clock_24h = 0;
		} else if (idx == 3) {
			s->date_short = IO_DATE_SHORT_DMY;
			s->date_long = IO_DATE_LONG_DMY;
			s->time_short = IO_TIME_SHORT_HHMM;
			s->time_long = IO_TIME_LONG_HHMMSS;
			s->first_day = IO_FIRSTDAY_MONDAY;
			s->clock_24h = 1;
		} else {
			s->date_short = IO_DATE_SHORT_ISO;
			s->date_long = IO_DATE_LONG_ISO;
			s->time_short = IO_TIME_SHORT_HHMM;
			s->time_long = IO_TIME_LONG_HHMMSS;
			s->clock_24h = 1;
		}
		break;
	case OV_SHORT_DATE:
		s->date_short = (u8)idx;
		break;
	case OV_LONG_DATE:
		s->date_long = (u8)idx;
		break;
	case OV_SHORT_TIME:
		s->time_short = (u8)idx;
		s->clock_24h = (u8)(idx != 2);
		break;
	case OV_LONG_TIME:
		s->time_long = (u8)idx;
		break;
	case OV_FIRST_DAY:
		s->first_day = (u8)idx;
		break;
	case OV_SLEEP_SCREEN: {
		static const u16 mins[8] = { 1, 3, 5, 10, 15, 30, 60, 0 };

		s->power_screen_min = mins[idx];
		break;
	}
	case OV_SLEEP: {
		static const u16 mins[8] = { 5, 10, 15, 30, 60, 120, 180, 0 };

		s->power_sleep_min = mins[idx];
		break;
	}
	case OV_FOCUS_MODE:
		s->focus_mode = (u8)idx;
		break;
	case OV_PROJECT_MODE:
		s->project_mode = (u8)idx;
		break;
	case OV_PAGE_SEARCH:
		gui_set.overlay = OV_NONE;
		settings_goto(idx);
		return;
	}
	gui_set.overlay = OV_NONE;
	gui_settings_commit();
}

int settings_handle_overlay_click(int x, int y)
{
	int kind = gui_set.overlay;
	int px = overlay_panel_x();
	int py = overlay_panel_y();
	int pw = gui_scale_px(OV_W);
	int ph = gui_scale_px(OV_H);
	int n = settings_overlay_count();
	int vis = overlay_visible_items();
	int list_y = ov_list_y(kind);

	if (!kind)
		return 0;
	if (!settings_in_rect(x, y, px, py, pw, ph)) {
		gui_set.overlay = OV_NONE;
		gui_mark_dirty();
		return 1;
	}
	int lx = x - (px + gui_scale_px(OV_LIST_PAD));
	int ly = y - (py + gui_scale_px(list_y));
	int ixw = pw - gui_scale_px(OV_LIST_PAD * 2);
	int ih = gui_scale_px(OV_ITEM_H);

	/* Click on the search field keeps the modal open. */
	if (ov_is_searchable(kind) && ly < 0)
		return 1;
	if (lx < 0 || lx >= ixw || ly < 0 || ly >= vis * ih)
		return 1;
	int row = ly / ih;
	int pos = gui_set.overlay_scroll + row;

	if (pos < 0 || pos >= n)
		return 1;
	gui_set.overlay_sel = pos;
	int idx = ov_actual_index(kind, pos);

	if (idx < 0)
		return 1;
	overlay_apply(kind, idx);
	return 1;
}

int settings_handle_overlay_key(char c)
{
	if (!gui_set.overlay)
		return 0;
	int kind = gui_set.overlay;

	if (ov_is_searchable(kind)) {
		int len = 0;

		while (gui_set.overlay_query[len] &&
		       len < (int)sizeof(gui_set.overlay_query) - 1)
			len++;
		if (c == 27) {
			if (len > 0) {
				gui_set.overlay_query[0] = '\0';
				gui_set.overlay_scroll = 0;
				gui_set.overlay_sel = 0;
				gui_mark_dirty();
				return 1;
			}
		} else if (c == '\b' || c == 127) {
			if (len > 0) {
				gui_set.overlay_query[len - 1] = '\0';
				gui_set.overlay_scroll = 0;
				gui_set.overlay_sel = 0;
				gui_mark_dirty();
			}
			return 1;
		} else if (c == '\r' || c == '\n') {
			int n = settings_overlay_count();

			if (n > 0) {
				int idx = ov_actual_index(kind, gui_set.overlay_sel);

				if (idx >= 0)
					overlay_apply(kind, idx);
				return 1;
			}
		} else if (c >= 32 && c < 127 && len < (int)sizeof(gui_set.overlay_query) - 1) {
			gui_set.overlay_query[len] = (char)c;
			gui_set.overlay_query[len + 1] = '\0';
			gui_set.overlay_scroll = 0;
			gui_set.overlay_sel = 0;
			gui_mark_dirty();
			return 1;
		}
	}
	if (c == 27) {
		gui_set.overlay = OV_NONE;
		gui_mark_dirty();
		return 1;
	}
	return 1;
}
