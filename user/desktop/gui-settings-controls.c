// SPDX-License-Identifier: GPL-2.0
#include <ironos/io/gfx.h>
#include <ironos/io/locale.h>
#include <ironos/io/locale-data.h>
#include <ironos/io/string.h>
#include <ironos/io/time.h>
#include <ironos/io/types.h>
#include <ironos/io/print.h>
#include <ironos/io/gui.h>

#include "gui-settings.h"

#define OV_X_OFF	60
#define OV_Y_OFF	36
#define OV_W		520
#define OV_H		480
#define OV_ITEM_H	34
#define OV_LIST_Y	56
#define OV_LIST_PAD	12

struct lang_def {
	int id;
	const char *native;
	const char *name_zh;
	const char *name_en;
	int installed;
};

static const struct lang_def languages[] = {
	{ 0, "简体中文", "中文(简体，中国)", "Chinese (Simplified, China)", 1 },
	{ 1, "繁體中文", "中文(繁體，台灣)", "Chinese (Traditional, Taiwan)", 1 },
	{ 2, "English (United States)", "英语(美国)", "English (United States)", 1 },
	{ 3, "English (United Kingdom)", "英语(英国)", "English (United Kingdom)", 1 },
	{ 4, "日本語", "日语(日本)", "Japanese (Japan)", 1 },
	{ 5, "한국어", "韩语(韩国)", "Korean (Korea)", 1 },
	{ 6, "Deutsch", "德语(德国)", "German (Germany)", 1 },
	{ 7, "Français", "法语(法国)", "French (France)", 1 },
	{ 8, "Español", "西班牙语(西班牙)", "Spanish (Spain)", 1 },
	{ 9, "Русский", "俄语(俄罗斯)", "Russian (Russia)", 1 },
	{ 10, "Português (Brasil)", "葡萄牙语(巴西)", "Portuguese (Brazil)", 1 },
	{ 11, "Italiano", "意大利语(意大利)", "Italian (Italy)", 1 },
};

#define LANG_COUNT ((int)(sizeof(languages) / sizeof(languages[0])))

struct region_profile {
	const char *code;
	const char *format_zh;
	const char *format_en;
	int prof; /* 0 zh, 1 en-US, 2 en-GB, 3 EU, 4 JP/KR, 5 other */
};

static const struct region_profile profiles[] = {
	{ "CN", "中文(简体，中国)", "Chinese (Simplified, China)", 0 },
	{ "TW", "中文(繁体，台湾)", "Chinese (Traditional, Taiwan)", 0 },
	{ "HK", "中文(繁体，香港)", "Chinese (Traditional, Hong Kong)", 0 },
	{ "MO", "中文(繁体，澳门)", "Chinese (Traditional, Macao)", 0 },
	{ "SG", "English (Singapore)", "English (Singapore)", 2 },
	{ "US", "英语(美国)", "English (United States)", 1 },
	{ "CA", "英语(加拿大)", "English (Canada)", 1 },
	{ "PH", "英语(菲律宾)", "English (Philippines)", 1 },
	{ "GB", "英语(英国)", "English (United Kingdom)", 2 },
	{ "AU", "英语(澳大利亚)", "English (Australia)", 2 },
	{ "NZ", "英语(新西兰)", "English (New Zealand)", 2 },
	{ "IE", "英语(爱尔兰)", "English (Ireland)", 2 },
	{ "IN", "英语(印度)", "English (India)", 2 },
	{ "ZA", "英语(南非)", "English (South Africa)", 2 },
	{ "JP", "日语(日本)", "Japanese (Japan)", 4 },
	{ "KR", "韩语(韩国)", "Korean (Korea)", 4 },
	{ "DE", "德语(德国)", "German (Germany)", 3 },
	{ "AT", "德语(奥地利)", "German (Austria)", 3 },
	{ "CH", "德语(瑞士)", "German (Switzerland)", 3 },
	{ "FR", "法语(法国)", "French (France)", 3 },
	{ "BE", "法语(比利时)", "French (Belgium)", 3 },
	{ "ES", "西班牙语(西班牙)", "Spanish (Spain)", 3 },
	{ "MX", "西班牙语(墨西哥)", "Spanish (Mexico)", 3 },
	{ "AR", "西班牙语(阿根廷)", "Spanish (Argentina)", 3 },
	{ "BR", "葡萄牙语(巴西)", "Portuguese (Brazil)", 3 },
	{ "PT", "葡萄牙语(葡萄牙)", "Portuguese (Portugal)", 3 },
	{ "RU", "俄语(俄罗斯)", "Russian (Russia)", 3 },
	{ "IT", "意大利语(意大利)", "Italian (Italy)", 3 },
	{ "NL", "荷兰语(荷兰)", "Dutch (Netherlands)", 3 },
	{ "PL", "波兰语(波兰)", "Polish (Poland)", 3 },
	{ "TR", "土耳其语(土耳其)", "Turkish (Turkiye)", 3 },
};

int settings_lang_count(void)
{
	return LANG_COUNT;
}

int settings_lang_id_at(int i)
{
	if (i < 0 || i >= LANG_COUNT)
		return 0;
	return languages[i].id;
}

int settings_lang_installed(int id)
{
	for (int i = 0; i < LANG_COUNT; i++) {
		if (languages[i].id == id)
			return languages[i].installed;
	}
	return 0;
}

const char *settings_lang_name(int id, int zh)
{
	for (int i = 0; i < LANG_COUNT; i++) {
		if (languages[i].id == id)
			return zh ? languages[i].name_zh : languages[i].name_en;
	}
	return "";
}

const char *settings_lang_native(int id)
{
	for (int i = 0; i < LANG_COUNT; i++) {
		if (languages[i].id == id)
			return languages[i].native;
	}
	return "";
}

static const struct region_profile *find_profile(const char *code)
{
	for (unsigned i = 0; i < sizeof(profiles) / sizeof(profiles[0]); i++) {
		if (strcmp(profiles[i].code, code) == 0)
			return &profiles[i];
	}
	return 0;
}

const char *settings_region_format_name(const struct iron_settings *s, int zh)
{
	const struct io_region *r = io_locale_region_at(s->region_index);
	const struct region_profile *p = r ? find_profile(r->code) : 0;

	if (p)
		return zh ? p->format_zh : p->format_en;
	if (r)
		return zh ? r->name_zh : r->name_en;
	return gui_l("Recommended", "推荐");
}

void settings_region_apply_recommended(struct iron_settings *s, int region_idx)
{
	const struct io_region *r = io_locale_region_at(region_idx);
	int prof = 3;

	if (r) {
		const struct region_profile *p = find_profile(r->code);

		if (p)
			prof = p->prof;
		else
			prof = 3;
	}
	switch (prof) {
	case 0: /* Chinese region */
		s->date_short = IO_DATE_SHORT_YMDSLASH;
		s->date_long = IO_DATE_LONG_CN;
		s->time_short = IO_TIME_SHORT_HM;
		s->time_long = IO_TIME_LONG_HMS;
		s->first_day = IO_FIRSTDAY_MONDAY;
		s->clock_24h = 1;
		break;
	case 1: /* en-US */
		s->date_short = IO_DATE_SHORT_MDY;
		s->date_long = IO_DATE_LONG_EN;
		s->time_short = IO_TIME_SHORT_12H;
		s->time_long = IO_TIME_LONG_12H;
		s->first_day = IO_FIRSTDAY_SUNDAY;
		s->clock_24h = 0;
		break;
	case 2: /* en-GB */
		s->date_short = IO_DATE_SHORT_DMY;
		s->date_long = IO_DATE_LONG_DMY;
		s->time_short = IO_TIME_SHORT_HHMM;
		s->time_long = IO_TIME_LONG_HHMMSS;
		s->first_day = IO_FIRSTDAY_MONDAY;
		s->clock_24h = 1;
		break;
	case 4: /* JP/KR */
		s->date_short = IO_DATE_SHORT_CN;
		s->date_long = IO_DATE_LONG_CN;
		s->time_short = IO_TIME_SHORT_HHMM;
		s->time_long = IO_TIME_LONG_HHMMSS;
		s->first_day = IO_FIRSTDAY_SUNDAY;
		s->clock_24h = 1;
		break;
	case 3:
	default: /* European style */
		s->date_short = IO_DATE_SHORT_DMY;
		s->date_long = IO_DATE_LONG_DMY;
		s->time_short = IO_TIME_SHORT_HHMM;
		s->time_long = IO_TIME_LONG_HHMMSS;
		s->first_day = IO_FIRSTDAY_MONDAY;
		s->clock_24h = 1;
		break;
	}
}

int settings_in_rect(int x, int y, int rx, int ry, int rw, int rh)
{
	return x >= rx && x < rx + rw && y >= ry && y < ry + rh;
}

void settings_notify(const char *text)
{
	snprintf(gui_set.toast, sizeof(gui_set.toast), "%s", text ? text : "");
	gui_set.toast_ms = (u32)io_jiffies();
	gui_mark_dirty();
}

void draw_settings_section_label(int x, int y, const char *text)
{
	gfx_text_bold_size_transparent(x, y, text, gui_theme_text(),
				       FONT_PX_CAPTION);
}

void draw_settings_card(int x, int y, int w, int h)
{
	gui_fill_round_rect(x, y, w, h, SET_CARD_RADIUS, gui_theme_card());
	gui_round_rect_outline(x, y, w, h, SET_CARD_RADIUS,
			       gui_theme_stroke(), 1);
}

void draw_settings_switch(int x, int y, int on, int hover)
{
	int sw = gui_scale_px(40);
	int sh = gui_scale_px(20);
	int knob = gui_scale_px(12);

	if (on) {
		gui_fill_round_rect(x, y, sw, sh, sh / 2,
				    hover ? gui_color_lighten(COL_ACCENT, 8) :
					    COL_ACCENT);
		gui_fill_circle(x + sw - sh / 2, y + sh / 2, knob, 0xffffff);
	} else {
		gui_fill_round_rect(x, y, sw, sh, sh / 2,
				    hover ? gui_theme_active_stroke() :
					    gui_theme_card());
		gui_round_rect_outline(x, y, sw, sh, sh / 2,
				       hover ? gui_theme_muted() :
					       gui_theme_active_stroke(), 1);
		gui_fill_circle(x + sh / 2, y + sh / 2, knob,
				gui_theme_muted());
	}
}

void draw_settings_toggle_row(int x, int y, int w, int h, const char *title,
			      const char *desc, int on, int hover)
{
	int tx = x + gui_scale_px(16);
	int sw = gui_scale_px(40);
	int sh = gui_scale_px(20);

	if (hover)
		gui_blend_round_rect(x, y, w, h, SET_CARD_RADIUS,
				     gui_theme_is_dark() ? 0xffffff : 0x000000, 10);
	gfx_text_size_transparent(tx, y + (desc && desc[0] ? gui_scale_px(10) :
				    (h - font_line_height(FONT_PX_BODY)) / 2),
				  title, gui_theme_text(), FONT_PX_BODY);
	if (desc && desc[0])
		gfx_text_size_transparent(tx, y + gui_scale_px(30), desc,
					  gui_theme_muted(), FONT_PX_CAPTION);
	draw_settings_switch(x + w - sw - gui_scale_px(16),
			     y + (h - sh) / 2, on, hover);
}

void draw_settings_button(int x, int y, int w, int h, const char *label,
			  int primary, int hover)
{
	u32 fill = primary ? COL_ACCENT :
		(hover ? gui_theme_control_hover() : gui_theme_card());
	u32 fg = primary ? 0xffffff : gui_theme_text();
	int tw = gfx_text_width_size(label, FONT_PX_CAPTION);

	gui_fill_round_rect(x, y, w, h, FLUENT_RADIUS_CONTROL,
			    primary && hover ?
			    gui_color_lighten(COL_ACCENT, 10) : fill);
	if (!primary)
		gui_round_rect_outline(x, y, w, h, FLUENT_RADIUS_CONTROL,
				       gui_theme_active_stroke(), 1);
	gfx_text_size_transparent(x + (w - tw) / 2,
				  y + (h - font_line_height(FONT_PX_CAPTION)) / 2,
				  label, fg, FONT_PX_CAPTION);
}

void draw_settings_link_row(int x, int y, int w, int h, const char *title,
			    const char *desc, const char *value, int hover)
{
	int tx = x + gui_scale_px(16);

	if (hover)
		gui_blend_round_rect(x, y, w, h, SET_CARD_RADIUS,
				     gui_theme_is_dark() ? 0xffffff : 0x000000, 10);
	gfx_text_size_transparent(tx, y + (desc && desc[0] ? gui_scale_px(10) :
				    (h - font_line_height(FONT_PX_BODY)) / 2),
				  title, gui_theme_text(), FONT_PX_BODY);
	if (desc && desc[0])
		gfx_text_size_transparent(tx, y + gui_scale_px(30), desc,
					  gui_theme_muted(), FONT_PX_CAPTION);
	if (value && value[0]) {
		int vw = gfx_text_width_size(value, FONT_PX_CAPTION);
		gfx_text_size_transparent(x + w - vw - gui_scale_px(32),
					  y + (h - font_line_height(FONT_PX_CAPTION)) / 2,
					  value, gui_theme_muted(),
					  FONT_PX_CAPTION);
	}
	/* Chevron */
	{
		int cx = x + w - gui_scale_px(18);
		int cy = y + h / 2;
		for (int i = 0; i < 4; i++) {
			gfx_pixel(cx - i + 1, cy - i, gui_theme_muted());
			gfx_pixel(cx - i + 1, cy + i, gui_theme_muted());
		}
	}
}

void draw_settings_back_button(int x, int y, int hover)
{
	int s = gui_scale_px(32);

	if (hover)
		gui_fill_round_rect(x, y, s, s, FLUENT_RADIUS_CONTROL,
				    gui_theme_control_hover());
	for (int i = 0; i < 6; i++) {
		gfx_fill(x + gui_scale_px(11) + i, y + gui_scale_px(14) + i,
			 2, 2, gui_theme_text());
		gfx_fill(x + gui_scale_px(11) + i, y + gui_scale_px(16) - i,
			 2, 2, gui_theme_text());
	}
}

void draw_settings_toast(const struct window *w)
{
	u32 now = (u32)io_jiffies();

	if (!gui_set.toast[0] || now - gui_set.toast_ms >= 3500)
		return;
	int tw = gfx_text_width_size(gui_set.toast, FONT_PX_CAPTION);
	int bw = tw + gui_scale_px(32);
	int bh = gui_scale_px(32);
	int bx = w->x + w->w - bw - gui_scale_px(24);
	int by = w->y + w->h - bh - gui_scale_px(20);

	gui_fill_round_rect(bx, by, bw, bh, FLUENT_RADIUS_CONTROL, 0x202020);
	gfx_text_size_transparent(bx + gui_scale_px(16),
				  by + (bh - font_line_height(FONT_PX_CAPTION)) / 2,
				  gui_set.toast, 0xffffff, FONT_PX_CAPTION);
}
