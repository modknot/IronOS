/* SPDX-License-Identifier: GPL-2.0 */

#include <ironos/io/gfx.h>
#include <ironos/io/gui.h>
#include <ironos/io/types.h>
#include <ironos/version.h>

#include "gui.h"

#define SET_ROWS	6
#define SET_ROW_H	(gui_scale_is_large() ? gui_scale_px(56) : gui_scale_px(68))
#define SET_ROW_GAP	(gui_scale_is_large() ? gui_scale_px(5) : gui_scale_px(8))
#define SET_TOP		(gui_scale_is_large() ? gui_scale_px(72) : gui_scale_px(80))
#define SET_PAD		(gui_scale_px(18))
#define SET_BTN_H	(gui_scale_px(32))

struct set_row {
	const char *label_en;
	const char *label_zh;
	const char *desc_en;
	const char *desc_zh;
	int choices;
	int choice_w;
};

static const struct set_row rows[SET_ROWS] = {
	{ "Language", "语言", "UI language and file names", "界面语言与文件名",
	  2, 84 },
	{ "Theme", "主题", "Dark or light appearance", "深色或浅色外观",
	  2, 84 },
	{ "Display scale", "显示缩放", "Layout density", "界面密度",
	  2, 84 },
	{ "Time format", "时间格式", "Taskbar and clock", "任务栏与时钟",
	  2, 96 },
	{ "Wallpaper", "壁纸", "Aurora or solid background", "极光或纯色背景",
	  2, 84 },
	{ "Accent", "强调色", "Buttons and highlights", "按钮与高亮",
	  3, 68 },
};

static int settings_top(const struct window *w)
{
	return w->y + TITLE_H + SET_TOP;
}

static int row_y(const struct window *w, int i)
{
	return settings_top(w) + i * (SET_ROW_H + SET_ROW_GAP);
}

static int row_width(const struct window *w)
{
	return w->w - SET_PAD * 2;
}

static int button_x(const struct window *w, int i, int j)
{
	int group_w = rows[i].choices * gui_scale_px(rows[i].choice_w) +
		      (rows[i].choices - 1) * gui_scale_px(8);
	int right = w->x + w->w - SET_PAD - gui_scale_px(12);

	return right - group_w + j * (gui_scale_px(rows[i].choice_w) +
				      gui_scale_px(8));
}

static int button_y(const struct window *w, int i)
{
	return row_y(w, i) + (SET_ROW_H - SET_BTN_H) / 2;
}

static int selected(int i, int j)
{
	switch (i) {
	case 0:
		return gui_language_zh() ? j == 0 : j == 1;
	case 1:
		return gui_theme_is_dark() ? j == 0 : j == 1;
	case 2:
		return gui_scale_is_large() ? j == 1 : j == 0;
	case 3:
		return gui_clock_is_24h() ? j == 0 : j == 1;
	case 4:
		return gui_wallpaper_is_aurora() ? j == 0 : j == 1;
	case 5:
		return gui_accent_index() == j;
	}
	return 0;
}

static const char *choice_label(int i, int j)
{
	static const char *lang_en[2] = { "Chinese", "English" };
	static const char *lang_zh[2] = { "中文", "English" };
	static const char *theme_en[2] = { "Dark", "Light" };
	static const char *theme_zh[2] = { "深色", "浅色" };
	static const char *scale_en[2] = { "100%", "125%" };
	static const char *scale_zh[2] = { "100%", "125%" };
	static const char *time_en[2] = { "24 hour", "12 hour" };
	static const char *time_zh[2] = { "24 小时", "12 小时" };
	static const char *wall_en[2] = { "Aurora", "Solid" };
	static const char *wall_zh[2] = { "极光", "纯色" };
	static const char *accent_en[3] = { "Ice", "Violet", "Mint" };
	static const char *accent_zh[3] = { "冰蓝", "紫罗兰", "薄荷" };

	switch (i) {
	case 0:
		return gui_language_zh() ? lang_zh[j] : lang_en[j];
	case 1:
		return gui_language_zh() ? theme_zh[j] : theme_en[j];
	case 2:
		return gui_language_zh() ? scale_zh[j] : scale_en[j];
	case 3:
		return gui_language_zh() ? time_zh[j] : time_en[j];
	case 4:
		return gui_language_zh() ? wall_zh[j] : wall_en[j];
	default:
		return gui_language_zh() ? accent_zh[j] : accent_en[j];
	}
}

static void draw_pill(const struct window *w, int i, int j)
{
	int x = button_x(w, i, j);
	int y = button_y(w, i);
	int bw = gui_scale_px(rows[i].choice_w);
	int on = selected(i, j);
	int hover = cursor_x >= x && cursor_x < x + bw &&
		    cursor_y >= y && cursor_y < y + SET_BTN_H;
	u32 fill = on ? COL_ACCENT :
		(hover ? gui_theme_control_hover() : gui_theme_control_fill());
	u32 text = on ? 0xffffff : COL_TEXT;

	gui_fill_round_rect(x, y, bw, SET_BTN_H, RADIUS_SM, fill);
	if (!on)
		gui_round_rect_outline(x, y, bw, SET_BTN_H, RADIUS_SM,
				       COL_BORDER, 1);
	if (hover && !on)
		gui_top_highlight(x, y, bw, RADIUS_SM, 30);
	gfx_text_size_transparent(x + (bw - gfx_text_width_size(choice_label(i, j),
					  FONT_PX_CAPTION)) / 2,
				  y + (SET_BTN_H - font_line_height(FONT_PX_CAPTION)) / 2,
				  choice_label(i, j), text, FONT_PX_CAPTION);
}

void paint_settings(const struct window *w)
{
	int x = w->x + SET_PAD;
	int top = w->y + TITLE_H;
	int i;

	gfx_fill(w->x + 1, top, w->w - 2, w->h - TITLE_H - 1, COL_BODY);

	gfx_text_size(w->x + SET_PAD, top + gui_scale_px(16),
		      gui_l("Settings", "设置"), COL_TEXT, COL_BODY,
		      FONT_PX_DISPLAY);
	gfx_text_size(w->x + SET_PAD, top + gui_scale_px(48),
		      gui_l("All preferences in one place",
			    "所有设置集中在这里"), COL_MUTED, COL_BODY,
		      FONT_PX_CAPTION);

	for (i = 0; i < SET_ROWS; i++) {
		int y = row_y(w, i);

		gui_fill_round_rect(w->x + SET_PAD, y, row_width(w),
				    SET_ROW_H, FLUENT_RADIUS_CARD,
				    gui_theme_card());
		gui_round_rect_outline(w->x + SET_PAD, y, row_width(w),
				       SET_ROW_H, FLUENT_RADIUS_CARD, COL_BORDER, 1);
		gui_top_highlight(w->x + SET_PAD + FLUENT_RADIUS_CARD, y,
				  row_width(w) - FLUENT_RADIUS_CARD * 2,
				  FLUENT_RADIUS_CARD, 18);

		gfx_text_size(x + gui_scale_px(14), y + gui_scale_px(12),
			      gui_language_zh() ? rows[i].label_zh :
						  rows[i].label_en,
			      COL_TEXT, gui_theme_card(), FONT_PX_BODY);
		gfx_text_size(x + gui_scale_px(14), y + gui_scale_px(36),
			      gui_language_zh() ? rows[i].desc_zh :
						  rows[i].desc_en,
			      COL_MUTED, gui_theme_card(), FONT_PX_CAPTION);

		for (int j = 0; j < rows[i].choices; j++)
			draw_pill(w, i, j);
	}

	gfx_text_size(x, w->y + w->h - gui_scale_px(24),
		      gui_settings_status(), COL_MUTED, COL_BODY,
		      FONT_PX_CAPTION);
	gfx_text_size(w->x + w->w - SET_PAD -
		      gfx_text_width_size("IronOS " IRONOS_VERSION, FONT_PX_CAPTION),
		      w->y + w->h - gui_scale_px(24), "IronOS " IRONOS_VERSION,
		      COL_MUTED, COL_BODY, FONT_PX_CAPTION);
}

static void apply_choice(int i, int j)
{
	switch (i) {
	case 0:
		gui_set_language(j == 0);
		break;
	case 1:
		gui_set_theme(j == 0);
		break;
	case 2:
		gui_set_ui_scale(j == 0 ? 100 : 125);
		break;
	case 3:
		gui_set_clock(j == 0);
		break;
	case 4:
		gui_set_wallpaper(j == 0);
		break;
	case 5:
		gui_set_accent(j);
		break;
	}
	gui_settings_save();
}

int gui_settings_click(int x, int y)
{
	int i;

	if (!set_win.visible)
		return 0;
	if (x < set_win.x || x >= set_win.x + set_win.w ||
	    y < set_win.y + TITLE_H || y >= set_win.y + set_win.h)
		return 0;

	for (i = 0; i < SET_ROWS; i++) {
		int by = button_y(&set_win, i);

		if (y < by || y >= by + SET_BTN_H)
			continue;
		for (int j = 0; j < rows[i].choices; j++) {
			int bx = button_x(&set_win, i, j);
			int bw = gui_scale_px(rows[i].choice_w);

			if (x >= bx && x < bx + bw) {
				apply_choice(i, j);
				return 1;
			}
		}
	}

	return 0;
}

