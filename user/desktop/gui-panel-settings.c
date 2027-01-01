// SPDX-License-Identifier: GPL-2.0
#include <ironos/io/auth.h>
#include <ironos/io/gfx.h>
#include <ironos/io/gui.h>
#include <ironos/io/locale-data.h>
#include <ironos/io/locale.h>
#include <ironos/io/string.h>
#include <ironos/io/time.h>
#include <ironos/io/types.h>
#include <ironos/version.h>
#include <ironos/io/print.h>

#include "gui-settings.h"

struct gui_set_state gui_set;

static const char *const section_en[SEC_COUNT] = {
	"System", "Devices", "Network & Internet", "Personalization", "Apps",
	"Accounts", "Time & language", "Accessibility", "Search", "Privacy",
	"Update & Security"
};
static const char *const section_zh[SEC_COUNT] = {
	"系统", "设备", "网络和 Internet", "个性化", "应用", "帐户",
	"时间和语言", "轻松使用", "搜索", "隐私", "更新和安全"
};
static const u32 section_colors[SEC_COUNT] = {
	0x3b82f6, 0x0ea5a4, 0x2563eb, 0xec4899, 0x6366f1,
	0xf59e0b, 0x0891b2, 0x8b5cf6, 0x14b8a6, 0x0f766e, 0x2f80ed
};

static const char *const page_title_en[PAGE_COUNT] = {
	"Home", "System", "Notifications & actions", "Focus assist",
	"Power & sleep", "Storage", "Tablet mode", "Multitasking",
	"Projecting to this PC", "Shared experiences", "System components",
	"Clipboard", "Remote Desktop", "Optional features", "System information",
	"Devices", "Network & Internet", "Personalization", "Apps", "Accounts",
	"Time & language", "Date & time", "Region", "Language", "Accessibility",
	"Search", "Privacy", "Update & Security", "Change date and time formats",
	"Date and Time properties", "Administrative language settings",
	"Spelling, typing and keyboard settings", "Sync your settings"
};
static const char *const page_title_zh[PAGE_COUNT] = {
	"主页", "系统", "通知和操作", "专注助手", "电源和睡眠", "存储",
	"平板电脑", "多任务处理", "投影到此电脑", "体验共享", "系统组件",
	"剪贴板", "远程桌面", "可选功能", "系统信息", "设备",
	"网络和 Internet", "个性化", "应用", "帐户", "时间和语言",
	"日期和时间", "区域", "语言", "轻松使用", "搜索", "隐私",
	"更新和安全", "更改数据格式", "日期和时间属性",
	"管理语言设置", "拼写、键入和键盘设置", "同步你的设置"
};

int settings_page_parent(int page)
{
	if (page == PAGE_HOME)
		return -1;
	if (page == PAGE_SYSTEM_MENU)
		return PAGE_HOME;
	if (page >= PAGE_SYSTEM_NOTIFICATIONS && page <= PAGE_SYSTEM_INFO)
		return PAGE_SYSTEM_MENU;
	if (page == PAGE_DATE_TIME || page == PAGE_REGION || page == PAGE_LANGUAGE)
		return PAGE_TIME_LANG;
	if (page == PAGE_DATE_CUSTOM)
		return PAGE_REGION;
	if (page == PAGE_DATE_ADVANCED)
		return PAGE_DATE_TIME;
	if (page == PAGE_LANG_MANAGE || page == PAGE_LANG_KEYBOARD ||
	    page == PAGE_LANG_SYNC)
		return PAGE_LANGUAGE;
	return PAGE_HOME;
}

int settings_page_section(int page)
{
	switch (page) {
	case PAGE_HOME:
		return -1;
	case PAGE_SYSTEM_MENU:
	case PAGE_SYSTEM_NOTIFICATIONS:
	case PAGE_SYSTEM_FOCUS:
	case PAGE_SYSTEM_POWER:
	case PAGE_SYSTEM_STORAGE:
	case PAGE_SYSTEM_TABLET:
	case PAGE_SYSTEM_MULTITASK:
	case PAGE_SYSTEM_PROJECT:
	case PAGE_SYSTEM_SHARED:
	case PAGE_SYSTEM_COMPONENTS:
	case PAGE_SYSTEM_CLIPBOARD:
	case PAGE_SYSTEM_REMOTE:
	case PAGE_SYSTEM_OPTIONAL:
	case PAGE_SYSTEM_INFO:
		return SEC_SYSTEM;
	case PAGE_DEVICES: return SEC_DEVICES;
	case PAGE_NETWORK: return SEC_NETWORK;
	case PAGE_PERSONALIZATION: return SEC_PERSONALIZATION;
	case PAGE_APPS: return SEC_APPS;
	case PAGE_ACCOUNTS: return SEC_ACCOUNTS;
	case PAGE_TIME_LANG:
	case PAGE_DATE_TIME:
	case PAGE_REGION:
	case PAGE_LANGUAGE:
	case PAGE_DATE_CUSTOM:
	case PAGE_DATE_ADVANCED:
	case PAGE_LANG_MANAGE:
	case PAGE_LANG_KEYBOARD:
	case PAGE_LANG_SYNC:
		return SEC_TIME_LANG;
	case PAGE_ACCESSIBILITY: return SEC_ACCESSIBILITY;
	case PAGE_SEARCH: return SEC_SEARCH;
	case PAGE_PRIVACY: return SEC_PRIVACY;
	case PAGE_UPDATE: return SEC_UPDATE;
	default: return -1;
	}
}

const char *settings_page_title_en(int page)
{
	return page >= 0 && page < PAGE_COUNT ? page_title_en[page] : "";
}

const char *settings_page_title_zh(int page)
{
	return page >= 0 && page < PAGE_COUNT ? page_title_zh[page] : "";
}

static int section_page(int sec)
{
	switch (sec) {
	case SEC_SYSTEM: return PAGE_SYSTEM_MENU;
	case SEC_DEVICES: return PAGE_DEVICES;
	case SEC_NETWORK: return PAGE_NETWORK;
	case SEC_PERSONALIZATION: return PAGE_PERSONALIZATION;
	case SEC_APPS: return PAGE_APPS;
	case SEC_ACCOUNTS: return PAGE_ACCOUNTS;
	case SEC_TIME_LANG: return PAGE_TIME_LANG;
	case SEC_ACCESSIBILITY: return PAGE_ACCESSIBILITY;
	case SEC_SEARCH: return PAGE_SEARCH;
	case SEC_PRIVACY: return PAGE_PRIVACY;
	default: return PAGE_UPDATE;
	}
}

int gui_settings_sidebar_w(void)
{
	int sw = gui_scale_px(SET_SIDEBAR_W);

	if (sw > set_win.w * 36 / 100)
		sw = set_win.w * 36 / 100;
	return sw;
}

int gui_settings_content_x(void)
{
	return set_win.x + gui_settings_sidebar_w() + gui_scale_px(16);
}

int gui_settings_content_w(void)
{
	return set_win.w - gui_settings_sidebar_w() - gui_scale_px(32);
}

int gui_settings_content_y(void)
{
	return set_win.y + TITLE_H + gui_scale_px(58);
}

int gui_settings_content_h(void)
{
	int h = set_win.y + set_win.h - gui_settings_content_y() - gui_scale_px(12);

	return h > 60 ? h : 60;
}

void settings_reset_state(void)
{
	memset(&gui_set, 0, sizeof(gui_set));
	gui_set.page = PAGE_HOME;
}

void settings_refresh_layout(void)
{
	int max;

	max = settings_page_scroll_limit(gui_set.page);

	if (gui_set.content_scroll > max)
		gui_set.content_scroll = max;
	if (gui_set.content_scroll < 0)
		gui_set.content_scroll = 0;
}

void settings_goto(int page)
{
	if (page < 0 || page >= PAGE_COUNT)
		return;
	gui_set.page = page;
	gui_set.content_scroll = 0;
	gui_set.overlay = OV_NONE;
	gui_set.manual_open = 0;
	gui_mark_dirty();
}

int settings_page_content_height(int page)
{
	switch (page) {
	case PAGE_HOME:
		return gui_scale_px(520);
	case PAGE_SYSTEM_MENU:
		return gui_scale_px(820);
	case PAGE_SYSTEM_NOTIFICATIONS:
	case PAGE_SYSTEM_FOCUS:
	case PAGE_SYSTEM_POWER:
	case PAGE_SYSTEM_TABLET:
	case PAGE_SYSTEM_REMOTE:
	case PAGE_SYSTEM_SHARED:
	case PAGE_SYSTEM_CLIPBOARD:
	case PAGE_SYSTEM_OPTIONAL:
	case PAGE_NETWORK:
	case PAGE_ACCOUNTS:
	case PAGE_ACCESSIBILITY:
	case PAGE_SEARCH:
	case PAGE_UPDATE:
		return gui_scale_px(620);
	case PAGE_SYSTEM_STORAGE:
		return gui_scale_px(560);
	case PAGE_SYSTEM_COMPONENTS:
		return gui_scale_px(700);
	case PAGE_SYSTEM_INFO:
		return gui_scale_px(560);
	case PAGE_SYSTEM_MULTITASK:
	case PAGE_DEVICES:
	case PAGE_APPS:
		return gui_scale_px(760);
	case PAGE_PERSONALIZATION:
		return gui_scale_px(820);
	case PAGE_PRIVACY:
		return gui_scale_px(1000);
	case PAGE_TIME_LANG:
		return gui_scale_px(600);
	case PAGE_DATE_TIME:
		return gui_scale_px(1120);
	case PAGE_REGION:
		return gui_scale_px(840);
	case PAGE_DATE_CUSTOM:
		return gui_scale_px(700);
	case PAGE_DATE_ADVANCED:
		return gui_scale_px(560);
	case PAGE_LANGUAGE: {
		int rows = gui_cfg()->preferred_lang_count;

		if (rows < 1)
			rows = 1;
		if (rows > 12)
			rows = 12;
		return gui_scale_px(500 + rows * 58 + 208);
	}
	case PAGE_LANG_MANAGE:
	case PAGE_LANG_KEYBOARD:
	case PAGE_LANG_SYNC:
		return gui_scale_px(560);
	default:
		return gui_scale_px(620);
	}
}

int settings_page_scroll_limit(int page)
{
	int ch = settings_page_content_height(page) - gui_settings_content_h();

	return ch > 0 ? ch : 0;
}

void settings_tick(void)
{
	if (gui_set.toast[0] &&
	    (u32)io_jiffies() - gui_set.toast_ms >= 3600) {
		gui_set.toast[0] = 0;
		gui_mark_dirty();
	}
}

static void draw_small_icon(int sec, int x, int y, int size)
{
	int cx = x + size / 2;
	int cy = y + size / 2;
	int s = size;
	u32 bg = section_colors[sec % SEC_COUNT];
	u32 fg = 0xffffff;

	gui_fill_round_rect(x, y, s, s, gui_scale_px(7),
			    gui_color_lighten(bg, 8));
	gui_blend_round_rect(x + s / 8, y + s / 12, s * 3 / 4, s / 3,
			     gui_scale_px(5), 0xffffff, 28);
	switch (sec) {
	case SEC_SYSTEM:
		gui_fill_round_rect(x + s * 22 / 100, y + s * 25 / 100,
				    s * 56 / 100, s * 38 / 100,
				    gui_scale_px(3), fg);
		gui_fill_round_rect(x + s * 38 / 100, y + s * 68 / 100,
				    s * 24 / 100, s * 9 / 100,
				    gui_scale_px(2), fg);
		gui_fill_round_rect(x + s * 28 / 100, y + s * 79 / 100,
				    s * 44 / 100, s * 6 / 100,
				    gui_scale_px(2), fg);
		break;
	case SEC_DEVICES:
		gui_fill_round_rect(x + s * 20 / 100, y + s * 32 / 100,
				    s * 60 / 100, s * 36 / 100,
				    gui_scale_px(4), fg);
		for (int r = 0; r < 2; r++)
			for (int c = 0; c < 4; c++)
				gui_fill_round_rect(x + s * (25 + c * 13) / 100,
						    y + s * (40 + r * 12) / 100,
						    s * 7 / 100, s * 6 / 100,
						    gui_scale_px(1), bg);
		break;
	case SEC_NETWORK:
		gui_circle_outline(cx, cy, s * 29 / 100, fg);
		gfx_fill(x + s * 22 / 100, cy, s * 56 / 100, gui_scale_px(2), fg);
		gfx_fill(cx, y + s * 21 / 100, gui_scale_px(2), s * 58 / 100, fg);
		gfx_fill(x + s * 29 / 100, cy - s * 12 / 100, s * 42 / 100,
			 gui_scale_px(1), fg);
		gfx_fill(x + s * 29 / 100, cy + s * 12 / 100, s * 42 / 100,
			 gui_scale_px(1), fg);
		break;
	case SEC_PERSONALIZATION:
		gui_fill_circle(cx, cy, s * 26 / 100, fg);
		gui_fill_circle(cx - s * 9 / 100, cy - s * 7 / 100,
				s * 5 / 100, bg);
		gui_fill_circle(cx + s * 10 / 100, cy - s * 8 / 100,
				s * 5 / 100, bg);
		gui_fill_circle(cx + s * 2 / 100, cy + s * 12 / 100,
				s * 5 / 100, bg);
		break;
	case SEC_APPS:
		for (int r = 0; r < 2; r++)
			for (int c = 0; c < 2; c++)
				gui_fill_round_rect(x + s * (25 + c * 28) / 100,
						    y + s * (25 + r * 28) / 100,
						    s * 21 / 100, s * 21 / 100,
						    gui_scale_px(2), fg);
		break;
	case SEC_ACCOUNTS:
		gui_fill_circle(cx, y + s * 36 / 100, s * 15 / 100, fg);
		gui_fill_round_rect(x + s * 22 / 100, y + s * 55 / 100,
				    s * 56 / 100, s * 23 / 100,
				    s * 11 / 100, fg);
		break;
	case SEC_TIME_LANG:
		gui_circle_outline(cx, cy, s * 27 / 100, fg);
		gfx_fill(cx, cy - s * 18 / 100, gui_scale_px(2), s * 18 / 100, fg);
		gfx_fill(cx, cy, s * 16 / 100, gui_scale_px(2), fg);
		gui_fill_circle(cx, cy, gui_scale_px(2), fg);
		break;
	case SEC_ACCESSIBILITY:
		gui_fill_circle(cx, y + s * 28 / 100, s * 11 / 100, fg);
		gui_fill_round_rect(x + s * 25 / 100, y + s * 43 / 100,
				    s * 50 / 100, s * 9 / 100,
				    gui_scale_px(2), fg);
		gfx_fill(cx - gui_scale_px(1), y + s * 50 / 100,
			 gui_scale_px(4), s * 30 / 100, fg);
		gfx_fill(x + s * 32 / 100, y + s * 76 / 100,
			 s * 16 / 100, gui_scale_px(3), fg);
		gfx_fill(x + s * 52 / 100, y + s * 76 / 100,
			 s * 16 / 100, gui_scale_px(3), fg);
		break;
	case SEC_SEARCH:
		gui_circle_outline(cx - s * 5 / 100, cy - s * 5 / 100,
				   s * 19 / 100, fg);
		gfx_fill(cx + s * 8 / 100, cy + s * 8 / 100,
			 s * 22 / 100, s * 7 / 100, fg);
		break;
	case SEC_PRIVACY:
		gui_fill_round_rect(x + s * 26 / 100, y + s * 24 / 100,
				    s * 48 / 100, s * 36 / 100,
				    s * 8 / 100, fg);
		for (int i = 0; i < s * 18 / 100; i++) {
			int bw = s * 48 / 100 - i * 2 * s * 48 / 100 /
				 (s * 18 / 100 + 1);

			if (bw > 0)
				gfx_fill(cx - bw / 2, y + s * 58 / 100 + i,
					 bw, 1, fg);
		}
		gui_fill_round_rect(x + s * 40 / 100, y + s * 34 / 100,
				    s * 20 / 100, s * 20 / 100,
				    s * 10 / 100, bg);
		break;
	default: /* Update */
		gui_circle_outline(cx, cy, s * 26 / 100, fg);
		gfx_fill(cx, cy - s * 26 / 100, s * 26 / 100,
			 s * 10 / 100, fg);
		gfx_fill(cx - s * 26 / 100, cy, s * 28 / 100,
			 s * 10 / 100, fg);
		gui_fill_circle(cx, cy, s * 8 / 100, bg);
		break;
	}
}

static void paint_home(const struct window *w)
{
	int x = gui_settings_content_x();
	int top = gui_settings_content_y() - gui_set.content_scroll;
	int wdt = gui_settings_content_w();
	int gap = gui_scale_px(12);
	int card_w = (wdt - gap) / 2;
	int card_h = gui_scale_px(64);
	int zh = gui_language_zh();

	(void)w;
	for (int i = 0; i < SEC_COUNT; i++) {
		int col = i % 2;
		int row = i / 2;
		int cx = x + col * (card_w + gap);
		int cy = top + row * (card_h + gap);
		int hover = settings_in_rect(cursor_x, cursor_y, cx, cy,
					     card_w, card_h);

		gui_fill_round_rect(cx, cy, card_w, card_h, SET_CARD_RADIUS,
				    gui_theme_card());
		gui_round_rect_outline(cx, cy, card_w, card_h, SET_CARD_RADIUS,
				       hover ? gui_theme_active_stroke() :
					       gui_theme_stroke(), 1);
		if (hover)
			gui_blend_round_rect(cx, cy, card_w, card_h,
					     SET_CARD_RADIUS,
					     gui_theme_is_dark() ? 0xffffff : 0x000000, 10);
		draw_small_icon(i, cx + gui_scale_px(14),
				cy + (card_h - gui_scale_px(40)) / 2,
				gui_scale_px(40));
		gfx_text_size_transparent(cx + gui_scale_px(66),
					  cy + (card_h - font_line_height(FONT_PX_BODY)) / 2,
					  gui_l(section_en[i], section_zh[i]),
					  gui_theme_text(), FONT_PX_BODY);
	}
}

void paint_settings(const struct window *w)
{
	int zh = gui_language_zh();
	int body_top = w->y + TITLE_H;
	int side_w = gui_settings_sidebar_w();
	int item_h = gui_scale_px(SET_ITEM_H);
	int list_top = body_top + gui_scale_px(120) - gui_scale_px(gui_set.sidebar_scroll);
	int cur_sec = settings_page_section(gui_set.page);
	int cx = gui_settings_content_x();
	int cy = gui_settings_content_y();
	int cw = gui_settings_content_w();
	int ch = gui_settings_content_h();
	int ocy0, ocy1, ocx0, ocx1;

	/* Window body background: Fluent standard settings canvas. */
	gfx_fill(w->x + 1, body_top, w->w - 2, w->h - TITLE_H - 1,
		 gui_theme_surface());

	/* Sidebar header: avatar, account name, search field. */
	gui_fill_circle(w->x + gui_scale_px(30), body_top + gui_scale_px(36),
			gui_scale_px(20), gui_theme_layer());
	gui_circle_outline(w->x + gui_scale_px(30), body_top + gui_scale_px(36),
			   gui_scale_px(20), gui_theme_stroke());
	gui_fill_circle(w->x + gui_scale_px(30), body_top + gui_scale_px(30),
			gui_scale_px(7), gui_theme_muted());
	gui_fill_round_rect(w->x + gui_scale_px(20), body_top + gui_scale_px(39),
			    gui_scale_px(20), gui_scale_px(10),
			    gui_scale_px(5), gui_theme_muted());
	gfx_text_size_transparent(w->x + gui_scale_px(58),
				  body_top + gui_scale_px(24),
				  gui_l("Administrator", "管理员"),
				  gui_theme_text(), FONT_PX_BODY);
	gfx_text_size_transparent(w->x + gui_scale_px(58),
				  body_top + gui_scale_px(42), IO_AUTH_ROOT_NAME,
				  gui_theme_muted(), FONT_PX_CAPTION);

	{
		int sx = w->x + gui_scale_px(14);
		int sy = body_top + gui_scale_px(64);
		int sw = side_w - gui_scale_px(28);
		int sh = gui_scale_px(30);

		gui_fill_round_rect(sx, sy, sw, sh, FLUENT_RADIUS_CONTROL,
				    gui_theme_card());
		gui_round_rect_outline(sx, sy, sw, sh, FLUENT_RADIUS_CONTROL,
				       gui_theme_stroke(), 1);
		gui_circle_outline(sx + gui_scale_px(15), sy + gui_scale_px(15),
				   gui_scale_px(5), gui_theme_muted());
		gfx_fill(sx + gui_scale_px(19), sy + gui_scale_px(19),
			 gui_scale_px(5), gui_scale_px(2), gui_theme_muted());
		gfx_text_size_transparent(sx + gui_scale_px(30),
					  sy + (sh - font_line_height(FONT_PX_CAPTION)) / 2,
					  gui_l("Find a setting", "查找设置"),
					  gui_theme_muted(), FONT_PX_CAPTION);
	}
	gfx_text_size_transparent(w->x + gui_scale_px(18),
				  body_top + gui_scale_px(101),
				  gui_l("Home", "主页"),
				  cur_sec < 0 ? COL_ACCENT : gui_theme_muted(),
				  FONT_PX_CAPTION);

	/* Sidebar category list. */
	{
		int clip_x0, clip_y0, clip_x1, clip_y1;

		gfx_clip_bounds(&clip_x0, &clip_y0, &clip_x1, &clip_y1);
		gfx_set_clip_bounds(w->x + 1, body_top + gui_scale_px(118),
				    w->x + side_w - 1, w->y + w->h - 1);
		for (int i = 0; i < SEC_COUNT; i++) {
			int iy = list_top + i * item_h;
			int ix = w->x + gui_scale_px(8);
			int iw = side_w - gui_scale_px(16);
			int ih = item_h - gui_scale_px(4);
			int sel = cur_sec == i;
			int hover = settings_in_rect(cursor_x, cursor_y, ix, iy, iw, ih);

			if (sel) {
				gui_fill_round_rect(ix, iy, iw, ih,
						    FLUENT_RADIUS_CONTROL,
						    gui_theme_card());
				gui_fill_round_rect(ix, iy + gui_scale_px(8),
						    gui_scale_px(3),
						    ih - gui_scale_px(16),
						    gui_scale_px(2), COL_ACCENT);
			} else if (hover) {
				gui_blend_round_rect(ix, iy, iw, ih,
						     FLUENT_RADIUS_CONTROL,
						     gui_theme_is_dark() ? 0xffffff : 0x000000, 12);
			}
			draw_small_icon(i, ix + gui_scale_px(12),
					iy + (ih - gui_scale_px(22)) / 2,
					gui_scale_px(22));
			gfx_text_size_transparent(ix + gui_scale_px(44),
						  iy + (ih - font_line_height(FONT_PX_BODY)) / 2,
						  gui_l(section_en[i], section_zh[i]),
						  gui_theme_text(), FONT_PX_BODY);
		}
		gfx_set_clip_bounds(clip_x0, clip_y0, clip_x1, clip_y1);
	}

	/* Right pane header: back arrow + page title. */
	gfx_clip_bounds(&ocx0, &ocy0, &ocx1, &ocy1);
	if (gui_set.page != PAGE_HOME) {
		int bx = cx - gui_scale_px(2);
		int by = body_top + gui_scale_px(12);
		int bhover = settings_in_rect(cursor_x, cursor_y, bx, by,
					      gui_scale_px(32),
					      gui_scale_px(32));

		draw_settings_back_button(bx, by, bhover);
	}
	{
		int tx = gui_set.page == PAGE_HOME ? cx :
			 cx + gui_scale_px(36);
		const char *title = gui_l(settings_page_title_en(gui_set.page),
				      settings_page_title_zh(gui_set.page));

		gfx_text_bold_size_transparent(tx, body_top + gui_scale_px(14),
					       title, gui_theme_text(),
					       FONT_PX_SUBTITLE);
	}

	/* Page body clipped to the right pane. */
	gfx_set_clip_bounds(cx - gui_scale_px(4), cy - gui_scale_px(2),
			    w->x + w->w - gui_scale_px(10),
			    w->y + w->h - gui_scale_px(8));
	switch (gui_set.page) {
	case PAGE_HOME:
		paint_home(w);
		break;
	case PAGE_SYSTEM_MENU:
		paint_set_system_menu(w);
		break;
	case PAGE_SYSTEM_STORAGE:
		paint_set_storage(w);
		break;
	case PAGE_SYSTEM_COMPONENTS:
		paint_set_components(w);
		break;
	case PAGE_SYSTEM_INFO:
		paint_set_system_info(w);
		break;
	case PAGE_TIME_LANG:
		paint_set_time_lang(w);
		break;
	case PAGE_DATE_TIME:
		paint_set_date_time(w);
		break;
	case PAGE_REGION:
		paint_set_region(w);
		break;
	case PAGE_LANGUAGE:
		paint_set_language(w);
		break;
	case PAGE_DATE_CUSTOM:
		paint_set_date_custom(w);
		break;
	case PAGE_DATE_ADVANCED:
		paint_set_date_advanced(w);
		break;
	case PAGE_LANG_MANAGE:
	case PAGE_LANG_KEYBOARD:
	case PAGE_LANG_SYNC:
		paint_set_lang_manage(w);
		break;
	default:
		paint_set_generic(w, gui_set.page);
		break;
	}
	gfx_set_clip_bounds(ocx0, ocy0, ocx1, ocy1);

	/* Scrollbar for the right pane. */
	{
		int total = settings_page_content_height(gui_set.page);
		int limit = settings_page_scroll_limit(gui_set.page);

		if (limit > 0) {
			int track_x = w->x + w->w - gui_scale_px(8);
			int track_y = cy;
			int track_h = ch;
			int thumb_h = track_h * ch / total;
			int thumb_y = track_y + (track_h - thumb_h) *
				      gui_set.content_scroll / limit;

			if (thumb_h < gui_scale_px(24))
				thumb_h = gui_scale_px(24);
			gui_fill_round_rect(track_x, track_y, gui_scale_px(3),
					    track_h, gui_scale_px(2),
					    gui_theme_divider());
			gui_fill_round_rect(track_x, thumb_y, gui_scale_px(3),
					    thumb_h, gui_scale_px(2),
					    gui_theme_muted());
		}
	}

	draw_settings_toast(w);
	if (gui_set.manual_open)
		settings_manual_draw(w);
	if (gui_set.overlay)
		paint_settings_overlay(w);
}

static int sidebar_item_at(int x, int y)
{
	int body_top = set_win.y + TITLE_H;
	int side_w = gui_settings_sidebar_w();
	int list_top = body_top + gui_scale_px(120) -
		       gui_scale_px(gui_set.sidebar_scroll);
	int item_h = gui_scale_px(SET_ITEM_H);

	if (x < set_win.x || x >= set_win.x + side_w)
		return -1;
	if (y < body_top + gui_scale_px(118) || y >= set_win.y + set_win.h)
		return -1;
	int idx = (y - list_top) / item_h;

	if (idx < 0 || idx >= SEC_COUNT)
		return -1;
	if ((y - list_top) % item_h >= item_h - gui_scale_px(4))
		return -1;
	return idx;
}

int gui_settings_click(int x, int y)
{
	if (!set_win.visible)
		return 0;
	if (x < set_win.x || x >= set_win.x + set_win.w ||
	    y < set_win.y + TITLE_H || y >= set_win.y + set_win.h)
		return 0;

	if (gui_set.overlay)
		return settings_handle_overlay_click(x, y);
	if (gui_set.manual_open)
		return settings_manual_click(x, y);

	/* Back button. */
	if (gui_set.page != PAGE_HOME) {
		int bx = gui_settings_content_x() - gui_scale_px(2);
		int by = set_win.y + TITLE_H + gui_scale_px(12);

		if (settings_in_rect(x, y, bx, by, gui_scale_px(32),
				     gui_scale_px(32))) {
			settings_goto(settings_page_parent(gui_set.page));
			return 1;
		}
	}

	/* Home entry in sidebar. */
	{
		int body_top = set_win.y + TITLE_H;
		int side_w = gui_settings_sidebar_w();

		if (settings_in_rect(x, y, set_win.x + gui_scale_px(14),
				     body_top + gui_scale_px(64),
				     side_w - gui_scale_px(28),
				     gui_scale_px(30))) {
			settings_open_overlay(OV_PAGE_SEARCH);
			return 1;
		}
		if (x < set_win.x + side_w && y >= body_top + gui_scale_px(92) &&
		    y < body_top + gui_scale_px(120)) {
			settings_goto(PAGE_HOME);
			return 1;
		}
	}

	int sec = sidebar_item_at(x, y);

	if (sec >= 0) {
		settings_goto(section_page(sec));
		return 1;
	}
	if (x < set_win.x + gui_settings_sidebar_w())
		return 1;

	int cx = gui_settings_content_x();
	int cy = gui_settings_content_y();
	int cw = gui_settings_content_w();
	int ch = gui_settings_content_h();

	if (x < cx || x >= cx + cw || y < cy || y >= cy + ch)
		return 0;

	if (gui_set.page == PAGE_HOME) {
		int gap = gui_scale_px(12);
		int card_w = (cw - gap) / 2;
		int card_h = gui_scale_px(64);
		int top = cy - gui_set.content_scroll;

		for (int i = 0; i < SEC_COUNT; i++) {
			int col = i % 2;
			int row = i / 2;
			int rx = cx + col * (card_w + gap);
			int ry = top + row * (card_h + gap);

			if (settings_in_rect(x, y, rx, ry, card_w, card_h)) {
				settings_goto(section_page(i));
				return 1;
			}
		}
		return 0;
	}

	switch (gui_set.page) {
	case PAGE_SYSTEM_MENU:
		return click_set_system_menu(x, y);
	case PAGE_SYSTEM_STORAGE:
		return click_set_storage(x, y);
	case PAGE_SYSTEM_COMPONENTS:
		return click_set_components(x, y);
	case PAGE_SYSTEM_INFO:
		return click_set_system_info(x, y);
	case PAGE_TIME_LANG:
		return click_set_time_lang(x, y);
	case PAGE_DATE_TIME:
		return click_set_date_time(x, y);
	case PAGE_REGION:
		return click_set_region(x, y);
	case PAGE_LANGUAGE:
		return click_set_language(x, y);
	case PAGE_DATE_CUSTOM:
		return click_set_date_custom(x, y);
	case PAGE_DATE_ADVANCED:
		return click_set_date_advanced(x, y);
	case PAGE_LANG_MANAGE:
	case PAGE_LANG_KEYBOARD:
	case PAGE_LANG_SYNC:
		return click_set_lang_manage(x, y);
	default:
		return click_set_generic(x, y, gui_set.page);
	}
}

void gui_settings_scroll(s8 wheel)
{
	if (!wheel || !set_win.visible)
		return;
	if (gui_set.overlay) {
		int vis = settings_overlay_visible();
		int max = settings_overlay_count();

		gui_set.overlay_scroll -= wheel * 3;
		if (gui_set.overlay_scroll > max - vis)
			gui_set.overlay_scroll = max - vis > 0 ? max - vis : 0;
		if (gui_set.overlay_scroll < 0)
			gui_set.overlay_scroll = 0;
		gui_mark_dirty();
		return;
	}
	if (gui_set.manual_open)
		return;
	{
		int side_w = gui_settings_sidebar_w();
		int list_h = set_win.h - TITLE_H - gui_scale_px(120);

		if (cursor_x < set_win.x + side_w) {
			int max = SEC_COUNT * gui_scale_px(SET_ITEM_H) - list_h;

			gui_set.sidebar_scroll -= wheel * gui_scale_px(24);
			if (gui_set.sidebar_scroll > max)
				gui_set.sidebar_scroll = max > 0 ? max : 0;
			if (gui_set.sidebar_scroll < 0)
				gui_set.sidebar_scroll = 0;
		} else {
			int limit = settings_page_scroll_limit(gui_set.page);

			gui_set.content_scroll -= wheel * gui_scale_px(44);
			if (gui_set.content_scroll > limit)
				gui_set.content_scroll = limit;
			if (gui_set.content_scroll < 0)
				gui_set.content_scroll = 0;
		}
		gui_mark_dirty();
	}
}

int gui_settings_key(char c)
{
	if (!set_win.visible)
		return 0;
	if (gui_set.overlay) {
		settings_handle_overlay_key(c);
		return 1;
	}
	if (gui_set.manual_open) {
		settings_manual_key(c);
		return 1;
	}
	if (c == 27) {
		if (gui_set.page == PAGE_HOME)
			return 0;
		int p = settings_page_parent(gui_set.page);

		settings_goto(p >= 0 ? p : PAGE_HOME);
		gui_mark_dirty();
		return 1;
	}
	return 1;
}
