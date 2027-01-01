// SPDX-License-Identifier: GPL-2.0
#include <ironos/io/gfx.h>
#include <ironos/io/gui.h>
#include <ironos/io/locale.h>
#include <ironos/io/locale-data.h>
#include <ironos/io/string.h>
#include <ironos/io/types.h>
#include <ironos/io/print.h>

#include "gui-settings.h"

#define LG_ROW	gui_scale_px(58)

static int lgx(void) { return gui_settings_content_x(); }
static int lgw(void) { return gui_settings_content_w(); }
static int lg_top(void) { return gui_settings_content_y() - gui_set.content_scroll; }

static int lg_logical_y(int y)
{
	return y - gui_settings_content_y() + gui_set.content_scroll;
}

static void lg_group_lines(int x, int y, int w, int rows, int row_h)
{
	for (int i = 1; i < rows; i++)
		gfx_blend_fill(x + gui_scale_px(14), y + i * row_h,
			       w - gui_scale_px(28), 1, gui_theme_divider(), 170);
}

static const char *display_lang_name(const struct iron_settings *s, int zh)
{
	return settings_lang_name(s->language_index, zh);
}

static const char *pref_lang_native(int id)
{
	/* Native names come from the same language table through id. */
	switch (id) {
	case 0: return "简体中文";
	case 1: return "繁體中文";
	case 2: return "English (United States)";
	case 3: return "English (United Kingdom)";
	case 4: return "日本語";
	case 5: return "한국어";
	case 6: return "Deutsch";
	case 7: return "Français";
	case 8: return "Español";
	case 9: return "Русский";
	case 10: return "Português (Brasil)";
	default: return "Italiano";
	}
}

struct lg_geo {
	int ov_y, pref_lbl, list_y, rows, add_y, rel_lbl, rel_y;
};

static void lg_layout(const struct iron_settings *s, int b, struct lg_geo *g)
{
	int ov_h = gui_scale_px(44) * 5;

	g->ov_y = b;
	g->pref_lbl = b + ov_h + gui_scale_px(16);
	g->list_y = g->pref_lbl + gui_scale_px(28);
	g->rows = s->preferred_lang_count;
	if (g->rows < 1)
		g->rows = 1;
	g->add_y = g->list_y + g->rows * LG_ROW;
	g->rel_lbl = g->add_y + gui_scale_px(54) + gui_scale_px(16);
	g->rel_y = g->rel_lbl + gui_scale_px(28);
}

static void draw_overview_row(int x, int y, int w, int h, const char *label,
			      const char *value, int clickable, int hover)
{
	if (hover && clickable)
		gui_blend_round_rect(x, y, w, h, 0,
				     gui_theme_is_dark() ? 0xffffff : 0x000000, 8);
	gfx_text_size_transparent(x + gui_scale_px(16),
				  y + (h - font_line_height(FONT_PX_BODY)) / 2,
				  label, gui_theme_text(), FONT_PX_BODY);
	{
		int vw = gfx_text_width_size(value, FONT_PX_CAPTION);
		int tx = x + w - vw - gui_scale_px(clickable ? 32 : 16);

		gfx_text_size_transparent(tx,
					  y + (h - font_line_height(FONT_PX_CAPTION)) / 2,
					  value, gui_theme_muted(), FONT_PX_CAPTION);
	}
	if (clickable) {
		int cx = x + w - gui_scale_px(18);
		int cy = y + h / 2;

		for (int i = 0; i < 4; i++) {
			gfx_pixel(cx - i + 1, cy - i, gui_theme_muted());
			gfx_pixel(cx - i + 1, cy + i, gui_theme_muted());
		}
	}
}

void paint_set_language(const struct window *w)
{
	int x = lgx(), wd = lgw(), b = lg_top();
	int zh = gui_language_zh();
	struct iron_settings *s = gui_cfg();
	struct lg_geo g;
	char val[128];
	int ov_h = gui_scale_px(44) * 5;
	int lh = gui_scale_px(52);

	(void)w;
	lg_layout(s, b, &g);
	draw_settings_card(x, g.ov_y, wd, ov_h);
	{
		const char *labels[5] = {
			zh ? "Windows 显示语言" : "Windows display language",
			zh ? "应用和网站" : "Apps & websites",
			zh ? "区域格式" : "Regional format",
			zh ? "键盘" : "Keyboard",
			zh ? "语音" : "Speech"
		};
		const char *vals[5] = {
			display_lang_name(s, zh),
			display_lang_name(s, zh),
			settings_region_format_name(s, zh),
			zh ? "中文(简体) - 美式键盘" : "Chinese (Simplified) - US keyboard",
			zh ? "未安装语音识别" : "Speech recognition not installed"
		};
		int clickable[5] = { 1, 1, 1, 1, 0 };

		for (int i = 0; i < 5; i++) {
			int ry = g.ov_y + i * gui_scale_px(44);
			int hover = settings_in_rect(cursor_x, cursor_y, x, ry, wd,
						     gui_scale_px(44));

			draw_overview_row(x, ry, wd, gui_scale_px(44), labels[i],
					  vals[i], clickable[i], hover);
		}
		lg_group_lines(x, g.ov_y, wd, 5, gui_scale_px(44));
	}

	draw_settings_section_label(x + gui_scale_px(4), g.pref_lbl,
				    zh ? "首选语言" : "Preferred languages");
	draw_settings_card(x, g.list_y, wd, g.rows * LG_ROW + gui_scale_px(54));
	for (int i = 0; i < g.rows && i < s->preferred_lang_count; i++) {
		int id = s->preferred_langs[i];
		int ry = g.list_y + i * LG_ROW;
		int hover = settings_in_rect(cursor_x, cursor_y, x, ry, wd, LG_ROW);

		if (hover)
			gui_blend_round_rect(x, ry, wd, LG_ROW, 0,
					     gui_theme_is_dark() ? 0xffffff : 0x000000, 8);
		gfx_text_size_transparent(x + gui_scale_px(16), ry + gui_scale_px(10),
					  pref_lang_native(id), gui_theme_text(),
					  FONT_PX_BODY);
		const char *sub = settings_lang_name(id, zh);
		if (id == s->language_index)
			snprintf(val, sizeof(val), "%s · %s", sub,
				 zh ? "Windows 显示语言" : "Windows display language");
		else if (!settings_lang_installed(id))
			snprintf(val, sizeof(val), "%s · %s", sub,
				 zh ? "语言包未安装" : "Language pack not installed");
		else
			snprintf(val, sizeof(val), "%s", sub);
		gfx_text_size_transparent(x + gui_scale_px(16), ry + gui_scale_px(32),
					  val, gui_theme_muted(), FONT_PX_CAPTION);
		if (id != s->language_index && s->preferred_lang_count > 1) {
			int bx = x + wd - gui_scale_px(64), by = ry + gui_scale_px(15);
			int bh = gui_scale_px(26);

			draw_settings_button(bx, by, gui_scale_px(48), bh,
					     zh ? "移除" : "Remove", 0,
					     settings_in_rect(cursor_x, cursor_y, bx, by,
							      gui_scale_px(48), bh));
		}
	}
	if (s->preferred_lang_count < 1) {
		gfx_text_size_transparent(x + gui_scale_px(16), g.list_y + gui_scale_px(16),
					  zh ? "未添加语言" : "No languages added",
					  gui_theme_muted(), FONT_PX_CAPTION);
	}
	lg_group_lines(x, g.list_y, wd, g.rows, LG_ROW);
	{
		int ay = g.add_y;
		int hover = settings_in_rect(cursor_x, cursor_y, x, ay, wd, gui_scale_px(54));
		int plus_x = x + gui_scale_px(22), plus_y = ay + gui_scale_px(27);

		if (hover)
			gui_blend_round_rect(x, ay, wd, gui_scale_px(54), 0,
					     gui_theme_is_dark() ? 0xffffff : 0x000000, 8);
		gfx_fill(plus_x - gui_scale_px(6), plus_y - gui_scale_px(1),
			 gui_scale_px(12), gui_scale_px(2), COL_ACCENT);
		gfx_fill(plus_x - gui_scale_px(1), plus_y - gui_scale_px(6),
			 gui_scale_px(2), gui_scale_px(12), COL_ACCENT);
		gfx_text_size_transparent(x + gui_scale_px(44),
					  ay + (gui_scale_px(54) - font_line_height(FONT_PX_BODY)) / 2,
					  zh ? "添加语言" : "Add a language",
					  COL_ACCENT, FONT_PX_BODY);
	}

	draw_settings_section_label(x + gui_scale_px(4), g.rel_lbl,
				    zh ? "相关设置" : "Related settings");
	draw_settings_card(x, g.rel_y, wd, lh * 4);
	draw_settings_link_row(x, g.rel_y, wd, lh,
			       zh ? "管理语言设置" : "Administrative language settings",
			       0, 0, settings_in_rect(cursor_x, cursor_y, x, g.rel_y, wd, lh));
	draw_settings_link_row(x, g.rel_y + lh, wd, lh,
			       zh ? "日期、时间和区域格式设置" : "Date, time & regional format settings",
			       0, 0, settings_in_rect(cursor_x, cursor_y, x, g.rel_y + lh, wd, lh));
	draw_settings_link_row(x, g.rel_y + lh * 2, wd, lh,
			       zh ? "拼写、键入和键盘设置" : "Spelling, typing & keyboard settings",
			       0, 0, settings_in_rect(cursor_x, cursor_y, x, g.rel_y + lh * 2, wd, lh));
	draw_settings_link_row(x, g.rel_y + lh * 3, wd, lh,
			       zh ? "同步你的设置" : "Sync your settings",
			       0, 0, settings_in_rect(cursor_x, cursor_y, x, g.rel_y + lh * 3, wd, lh));
	lg_group_lines(x, g.rel_y, wd, 4, lh);
}

int click_set_language(int x, int y)
{
	int cx = lgx(), cw = lgw();
	int ly = lg_logical_y(y);
	struct iron_settings *s = gui_cfg();
	struct lg_geo g;
	int lh = gui_scale_px(52);

	if (x < cx || x >= cx + cw)
		return 0;
	lg_layout(s, 0, &g);
	if (ly >= g.ov_y && ly < g.ov_y + gui_scale_px(44) * 5) {
		int row = (ly - g.ov_y) / gui_scale_px(44);

		if (row == 0 || row == 1)
			settings_open_overlay(OV_LANG_DISPLAY);
		else if (row == 2)
			settings_goto(PAGE_REGION);
		else if (row == 3)
			settings_goto(PAGE_LANG_KEYBOARD);
		else
			settings_notify(gui_language_zh() ? "未安装语音识别组件" :
					"Speech recognition is not installed");
		return 1;
	}
	for (int i = 0; i < s->preferred_lang_count; i++) {
		int ry = g.list_y + i * LG_ROW;

		if (ly < ry || ly >= ry + LG_ROW)
			continue;
		int id = s->preferred_langs[i];
		int bx = cx + cw - gui_scale_px(64), by = ry + gui_scale_px(15);
		int bh = gui_scale_px(26);

		if (id != s->language_index && s->preferred_lang_count > 1 &&
		    settings_in_rect(x, ly, bx, by, gui_scale_px(48), bh)) {
			for (int j = i; j < s->preferred_lang_count - 1; j++)
				s->preferred_langs[j] = s->preferred_langs[j + 1];
			s->preferred_lang_count--;
			gui_settings_commit();
			settings_notify(gui_language_zh() ? "已移除语言" : "Language removed");
			return 1;
		}
		s->language_index = (u8)id;
		gui_settings_commit();
		if (!settings_lang_installed(id))
			settings_notify(gui_language_zh() ?
					"该语言的界面翻译包尚未安装，文本将回退为英语" :
					"Language pack not installed; text falls back to English");
		else
			settings_notify(gui_language_zh() ? "显示语言已更改" :
					"Display language changed");
		return 1;
	}
	if (ly >= g.add_y && ly < g.add_y + gui_scale_px(54)) {
		settings_open_overlay(OV_LANG_ADD);
		return 1;
	}
	if (ly >= g.rel_y && ly < g.rel_y + lh * 4) {
		int row = (ly - g.rel_y) / lh;

		if (row == 0) settings_goto(PAGE_LANG_MANAGE);
		else if (row == 1) settings_goto(PAGE_REGION);
		else if (row == 2) settings_goto(PAGE_LANG_KEYBOARD);
		else settings_goto(PAGE_LANG_SYNC);
		return 1;
	}
	return 0;
}

/* ---------------- Administrative language settings ---------------- */

static void admin_toggle_row(int x, int y, int w, int h, const char *title,
			     const char *desc, int toggle_idx)
{
	struct iron_settings *s = gui_cfg();
	int hover = settings_in_rect(cursor_x, cursor_y, x, y, w, h);

	draw_settings_card(x, y, w, h);
	draw_settings_toggle_row(x, y, w, h, title, desc,
				 s->toggles[toggle_idx], hover);
}

static int admin_toggle_click(int x, int y, int cx, int cw, int ry, int h,
			      int toggle_idx)
{
	if (!settings_in_rect(x, y, cx, ry, cw, h))
		return 0;
	gui_cfg()->toggles[toggle_idx] ^= 1;
	gui_settings_commit();
	return 1;
}

void paint_set_lang_manage(const struct window *w)
{
	int x = lgx(), wd = lgw(), y = lg_top();
	int zh = gui_language_zh();
	struct iron_settings *s = gui_cfg();
	int rh = gui_scale_px(62);
	char val[128];

	(void)w;
	if (gui_set.page == PAGE_LANG_MANAGE) {
		draw_settings_section_label(x + 4, y, zh ? "Windows 显示语言" : "Windows display language");
		y += gui_scale_px(28);
		draw_settings_card(x, y, wd, rh);
		draw_settings_link_row(x, y, wd, rh, zh ? "Windows 显示语言" : "Windows display language",
				       zh ? "选择系统界面显示使用的语言" : "Choose the language used by the system UI",
				       display_lang_name(s, zh),
				       settings_in_rect(cursor_x, cursor_y, x, y, wd, rh));
		y += rh + gui_scale_px(14);
		draw_settings_section_label(x + 4, y, zh ? "相关设置" : "Related settings");
		y += gui_scale_px(28);
		int lh = gui_scale_px(58);

		draw_settings_card(x, y, wd, lh * 3);
		draw_settings_link_row(x, y, wd, lh,
				       zh ? "更改系统区域设置..." : "Change system locale...",
				       zh ? "当前系统区域：中国 (zh-CN)" : "Current system locale: China (zh-CN)",
				       0, settings_in_rect(cursor_x, cursor_y, x, y, wd, lh));
		draw_settings_link_row(x, y + lh, wd, lh,
				       zh ? "复制设置..." : "Copy settings...",
				       zh ? "复制当前语言和格式到系统帐户" : "Copy language and formats to system accounts",
				       0, settings_in_rect(cursor_x, cursor_y, x, y + lh, wd, lh));
		draw_settings_link_row(x, y + lh * 2, wd, lh,
				       zh ? "语言首选项" : "Language preferences",
				       zh ? "返回首选语言页面" : "Back to preferred languages",
				       0, settings_in_rect(cursor_x, cursor_y, x, y + lh * 2, wd, lh));
		lg_group_lines(x, y, wd, 3, lh);
	} else if (gui_set.page == PAGE_LANG_KEYBOARD) {
		draw_settings_section_label(x + 4, y, zh ? "键盘与输入法" : "Keyboards & input");
		y += gui_scale_px(28);
		snprintf(val, sizeof(val), "%s",
			 zh ? "中文(简体，中国) · 美式键盘" : "Chinese (Simplified, China) · US keyboard");
		draw_settings_card(x, y, wd, gui_scale_px(54));
		draw_settings_link_row(x, y, wd, gui_scale_px(54),
				       zh ? "当前输入法" : "Current input method",
				       val, zh ? "默认" : "Default", 0);
		y += gui_scale_px(54) + gui_scale_px(14);
		draw_settings_section_label(x + 4, y, zh ? "拼写和键入" : "Spelling & typing");
		y += gui_scale_px(28);
		admin_toggle_row(x, y, wd, rh,
				 zh ? "显示文本建议" : "Show text suggestions",
				 zh ? "键入时在候选栏显示建议" : "Show suggestions as you type",
				 T_DEV_TYPING);
		y += rh + gui_scale_px(8);
		draw_settings_card(x, y, wd, rh);
		draw_settings_link_row(x, y, wd, rh,
				       zh ? "添加键盘" : "Add a keyboard",
				       zh ? "添加其他输入语言" : "Add another input language",
				       0, settings_in_rect(cursor_x, cursor_y, x, y, wd, rh));
		y += rh + gui_scale_px(8);
		draw_settings_card(x, y, wd, rh);
		draw_settings_link_row(x, y, wd, rh,
				       zh ? "高级键盘设置" : "Advanced keyboard settings",
				       zh ? "输入语言热键与替换默认输入法" : "Input language hotkeys and default method",
				       0, settings_in_rect(cursor_x, cursor_y, x, y, wd, rh));
	} else {
		draw_settings_section_label(x + 4, y, zh ? "同步设置" : "Sync settings");
		y += gui_scale_px(28);
		admin_toggle_row(x, y, wd, rh,
				 zh ? "同步你的设置" : "Sync your settings",
				 zh ? "在登录的设备之间同步设置" : "Sync settings across signed-in devices",
				 T_ACCT_SYNC);
		y += rh + gui_scale_px(8);
		admin_toggle_row(x, y, wd, rh,
				 zh ? "剪贴板同步" : "Clipboard sync",
				 zh ? "同步复制的文本和图片" : "Sync copied text and images",
				 T_CLIP_SYNC);
		y += rh + gui_scale_px(8);
		admin_toggle_row(x, y, wd, rh,
				 zh ? "共享体验" : "Shared experiences",
				 zh ? "允许应用在设备间共享数据" : "Allow apps to share data across devices",
				 T_SHARED_SYNC);
		y += rh + gui_scale_px(14);
		draw_settings_card(x, y, wd, gui_scale_px(58));
		draw_settings_link_row(x, y, wd, gui_scale_px(58),
				       zh ? "同步状态" : "Sync status",
				       zh ? "本地帐户使用本机设置；跨设备同步尚未接入云服务" :
				       "Local accounts use on-device settings; cloud sync is not configured",
				       0, 0);
	}
}

int click_set_lang_manage(int x, int y)
{
	int cx = lgx(), cw = lgw();
	int ly = lg_logical_y(y);
	int y0 = 0;
	int rh = gui_scale_px(62);
	int lh = gui_scale_px(58);
	int zh = gui_language_zh();
	struct iron_settings *s = gui_cfg();

	if (x < cx || x >= cx + cw)
		return 0;
	if (gui_set.page == PAGE_LANG_MANAGE) {
		y0 += gui_scale_px(28);
		if (settings_in_rect(x, ly, cx, y0, cw, rh)) {
			settings_open_overlay(OV_LANG_DISPLAY);
			return 1;
		}
		y0 += rh + gui_scale_px(14) + gui_scale_px(28);
		if (ly >= y0 && ly < y0 + lh * 3) {
			int row = (ly - y0) / lh;

			if (row == 0) settings_goto(PAGE_REGION);
			else if (row == 1)
				settings_notify(zh ? "设置已复制到系统帐户" :
						"Settings copied to system accounts");
			else settings_goto(PAGE_LANGUAGE);
			return 1;
		}
	} else if (gui_set.page == PAGE_LANG_KEYBOARD) {
		y0 += gui_scale_px(28) + gui_scale_px(54) + gui_scale_px(14) +
		      gui_scale_px(28);
		if (admin_toggle_click(x, ly, cx, cw, y0, rh, T_DEV_TYPING))
			return 1;
		y0 += rh + gui_scale_px(8);
		if (settings_in_rect(x, ly, cx, y0, cw, rh)) {
			settings_notify(zh ? "请在首选语言中添加语言包" :
					"Add a language pack in Preferred languages");
			return 1;
		}
		y0 += rh + gui_scale_px(8);
		if (settings_in_rect(x, ly, cx, y0, cw, rh)) {
			settings_notify(zh ? "当前使用默认键盘布局：美式键盘" :
					"Using default layout: US keyboard");
			return 1;
		}
	} else {
		y0 += gui_scale_px(28);
		if (admin_toggle_click(x, ly, cx, cw, y0, rh, T_ACCT_SYNC))
			return 1;
		y0 += rh + gui_scale_px(8);
		if (admin_toggle_click(x, ly, cx, cw, y0, rh, T_CLIP_SYNC))
			return 1;
		y0 += rh + gui_scale_px(8);
		if (admin_toggle_click(x, ly, cx, cw, y0, rh, T_SHARED_SYNC))
			return 1;
	}
	(void)s;
	return 0;
}
