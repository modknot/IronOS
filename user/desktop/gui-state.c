/* SPDX-License-Identifier: GPL-2.0 */

#include <ironos/io/gfx.h>
#include <ironos/io/font.h>
#include <ironos/io/gui.h>
#include <ironos/io/persist.h>
#include <ironos/io/print.h>
#include <ironos/io/string.h>
#include <ironos/io/types.h>

#include "gui.h"

enum {
	ACCENT_ICE = 0,
	ACCENT_VIOLET,
	ACCENT_MINT,
	ACCENT_COUNT
};

static int language_zh = 1;
static int theme_dark = 1;
static int clock_24h = 1;
static int wallpaper_aurora = 1;
static int accent = ACCENT_ICE;
static int animations = 1;
static char settings_status[96] =
	"Settings load from /disk/SETTINGS.CFG at boot";

const char *gui_l(const char *en, const char *zh)
{
	return language_zh ? zh : en;
}

int gui_language_zh(void)
{
	return language_zh;
}

void gui_set_language(int zh)
{
	language_zh = zh ? 1 : 0;
	gui_desktop_invalidate();
	gui_mark_dirty();
}

const char *gui_app_name(int app)
{
	switch (app) {
	case 0:
		return gui_l("Terminal", "终端");
	case 1:
		return gui_l("Files", "文件");
	case 2:
		return gui_l("System", "系统");
	case 3:
		return gui_l("Clock", "时钟");
	case 4:
		return gui_l("Network", "网络");
	case 5:
		return gui_l("Settings", "设置");
	case 6:
		return gui_l("Editor", "编辑器");
	case 7:
		return gui_l("Viewer", "图片");
	case 8:
		return gui_l("Packages", "软件包");
	case 9:
		return gui_l("Calculator", "计算器");
	default:
		return gui_l("Power", "电源");
	}
}

int gui_theme_is_dark(void)
{
	return theme_dark;
}

void gui_set_theme(int dark)
{
	int i;

	theme_dark = dark ? 1 : 0;
	for (i = 0; i < APP_COUNT; i++) {
		if (gui_apps[i].win)
			gui_apps[i].win->title_bg = COL_TITLE;
	}
	wallpaper_rebuild();
	gui_desktop_invalidate();
	gui_mark_dirty();
}

int gui_clock_is_24h(void)
{
	return clock_24h;
}

void gui_toggle_clock(void)
{
	clock_24h = !clock_24h;
	gui_mark_dirty();
}

void gui_set_clock(int on)
{
	clock_24h = on ? 1 : 0;
	gui_mark_dirty();
}

int gui_wallpaper_is_aurora(void)
{
	return wallpaper_aurora;
}

void gui_set_wallpaper(int aurora)
{
	wallpaper_aurora = aurora ? 1 : 0;
	wallpaper_rebuild();
	gui_desktop_invalidate();
	gui_mark_dirty();
}

int gui_animations_enabled(void)
{
	return animations;
}

void gui_set_animations(int on)
{
	animations = on ? 1 : 0;
	gui_mark_dirty();
}

int gui_scale_is_large(void)
{
	return gfx_ui_scale() >= 125;
}

void gui_set_ui_scale(int percent)
{
	if (percent < 100)
		percent = 100;
	if (percent > 125)
		percent = 125;
	gfx_set_ui_scale(percent);
	font_set_scale(percent);
	gui_relayout();
	gui_mark_dirty();
}

void gui_cycle_accent(void)
{
	accent = (accent + 1) % ACCENT_COUNT;
	gui_desktop_invalidate();
	gui_mark_dirty();
}

void gui_set_accent(int index)
{
	if (index < 0 || index >= ACCENT_COUNT)
		return;
	accent = index;
	gui_desktop_invalidate();
	gui_mark_dirty();
}

int gui_accent_index(void)
{
	return accent;
}

const char *gui_settings_status(void)
{
	return settings_status;
}

int gui_settings_load(void)
{
	struct iron_settings s;
	int r;

	r = persist_settings_load(&s);
	if (r < 0) {
		snprintf(settings_status, sizeof(settings_status),
			 "No saved settings; defaults in use");
		io_print("settings: no valid slot, using defaults\n");
		return -1;
	}

	gui_set_language(s.language_zh);
	gui_set_theme(s.theme_dark);
	gui_set_clock(s.clock_24h);
	gui_set_wallpaper(s.wallpaper_aurora);
	gui_set_accent(s.accent);
	gui_set_animations(s.animations);
	gui_set_ui_scale(s.scale ? 125 : 100);

	snprintf(settings_status, sizeof(settings_status),
		 "Loaded from /disk/SETTINGS.CFG");
	return 0;
}

int gui_settings_save(void)
{
	struct iron_settings s;
	int r;

	memset(&s, 0, sizeof(s));
	s.language_zh = (u8)(language_zh ? 1 : 0);
	s.theme_dark = (u8)(theme_dark ? 1 : 0);
	s.clock_24h = (u8)(clock_24h ? 1 : 0);
	s.wallpaper_aurora = (u8)(wallpaper_aurora ? 1 : 0);
	s.accent = (u8)accent;
	s.animations = (u8)(animations ? 1 : 0);
	s.scale = (u8)(gui_scale_is_large() ? 1 : 0);

	r = persist_settings_save(&s);
	if (r < 0) {
		snprintf(settings_status, sizeof(settings_status),
			 "Save failed: /disk is not writable");
		io_print("settings: save failed\n");
		return -1;
	}

	snprintf(settings_status, sizeof(settings_status),
		 "Saved to /disk/SETTINGS.CFG");
	return 0;
}

int gui_settings_reset(void)
{
	int r = persist_settings_erase();

	if (r < 0)
		return -1;
	gui_set_language(1);
	gui_set_theme(1);
	gui_set_clock(1);
	gui_set_wallpaper(1);
	gui_set_accent(0);
	gui_set_animations(1);
	gui_set_ui_scale(100);
	snprintf(settings_status, sizeof(settings_status),
		 "Defaults restored; file erased");
	return 0;
}

u32 gui_accent_color(void)
{
	static const u32 dark[ACCENT_COUNT] = {
		0x60cdff, 0xc58cff, 0x59d99a
	};
	static const u32 light[ACCENT_COUNT] = {
		0x0f6cbd, 0x7b3fc4, 0x0e7a4a
	};

	return theme_dark ? dark[accent] : light[accent];
}

u32 gui_theme_surface(void)
{
	return theme_dark ? FLUENT_DARK_SURFACE : 0xf3f3f3;
}

u32 gui_theme_layer(void)
{
	return theme_dark ? FLUENT_DARK_LAYER : 0xeaeaea;
}

u32 gui_theme_card(void)
{
	return theme_dark ? FLUENT_DARK_CARD : 0xffffff;
}

u32 gui_theme_title(void)
{
	return theme_dark ? FLUENT_DARK_TITLE : 0xf7f7f7;
}

u32 gui_theme_stroke(void)
{
	return theme_dark ? FLUENT_DARK_STROKE : 0xcfcfcf;
}

u32 gui_theme_divider(void)
{
	return theme_dark ? FLUENT_DARK_DIVIDER : 0xdcdcdc;
}

u32 gui_theme_text(void)
{
	return theme_dark ? FLUENT_DARK_TEXT : 0x1a1a1a;
}

u32 gui_theme_muted(void)
{
	return theme_dark ? FLUENT_DARK_TEXT_SECONDARY : 0x5f5f5f;
}

u32 gui_theme_active_stroke(void)
{
	return theme_dark ? 0x5c5c5c : 0x9a9a9a;
}

u32 gui_theme_wall_text(void)
{
	return theme_dark ? 0xffffff : 0x1a2333;
}

u32 gui_theme_wall_shadow(void)
{
	return theme_dark ? 0x0a1018 : 0xd7e0ea;
}

u32 gui_theme_hover_tint(void)
{
	return theme_dark ? 0xffffff : 0x000000;
}

u32 gui_theme_tile_tint(void)
{
	return theme_dark ? 0xffffff : 0xffffff;
}

u32 gui_theme_control_fill(void)
{
	return theme_dark ? 0x2f2f2f : 0xffffff;
}

u32 gui_theme_control_hover(void)
{
	return theme_dark ? 0x3a3a3a : 0xe8e8e8;
}

u32 gui_theme_control_selected(void)
{
	return gui_accent_color();
}
