/* SPDX-License-Identifier: GPL-2.0 */

#include <ironos/io/gfx.h>
#include <ironos/io/font.h>
#include <ironos/io/gui.h>
#include <ironos/io/locale.h>
#include <ironos/io/locale-data.h>
#include <ironos/io/persist.h>
#include <ironos/io/print.h>
#include <ironos/io/string.h>
#include <ironos/io/types.h>

#include "gui.h"
#include "gui-i18n.h"
#include "gui-settings.h"

enum {
	ACCENT_BLUE = 0,
	ACCENT_VIOLET,
	ACCENT_MINT,
	ACCENT_COUNT
};

static struct iron_settings cfg;
static int cfg_ready;
static char settings_status[128] = "Settings load from /iron/cfg/settings.bin at boot";

struct iron_settings *gui_cfg(void)
{
	if (!cfg_ready) {
		gui_cfg_defaults(&cfg);
		cfg_ready = 1;
	}
	return &cfg;
}

void gui_cfg_defaults(struct iron_settings *s)
{
	int cn = io_locale_find_region_code("CN");

	memset(s, 0, sizeof(*s));
	s->language_zh = 1;
	s->language_index = 0;
	s->theme_dark = 0;
	s->clock_24h = 1;
	s->wallpaper_aurora = 1;
	s->accent = ACCENT_BLUE;
	s->animations = 1;
	s->scale = 0;
	s->region_index = (u16)(cn >= 0 ? cn : 0);
	s->timezone_index = (u16)io_locale_region_tz(s->region_index);
	s->auto_time = 1;
	s->auto_timezone = 1;
	s->dst_auto = 1;
	s->date_short = IO_DATE_SHORT_YMDSLASH;
	s->date_long = IO_DATE_LONG_CN;
	s->time_short = IO_TIME_SHORT_HM;
	s->time_long = IO_TIME_LONG_HMS;
	s->first_day = IO_FIRSTDAY_MONDAY;
	s->extra_calendar = IO_EXTRA_CAL_NONE;
	s->preferred_lang_count = 1;
	s->preferred_langs[0] = 0;
	s->toggles[T_NOTIF_MASTER] = 1;
	s->toggles[T_NOTIF_BANNER] = 1;
	s->toggles[T_NOTIF_ACTION] = 1;
	s->toggles[T_NOTIF_TIPS] = 1;
	s->toggles[T_FOCUS_RULE_TIME] = 1;
	s->toggles[T_STORAGE_SENSE] = 1;
	s->toggles[T_MULTI_SNAP] = 1;
	s->toggles[T_MULTI_DESKTOP] = 1;
	s->toggles[T_MULTI_TIMELINE] = 1;
	s->toggles[T_PROJECT_NOTIFY] = 1;
	s->toggles[T_CLIP_HISTORY] = 1;
	s->toggles[T_OPT_TERMINAL] = 1;
	s->toggles[T_OPT_EDITOR] = 1;
	s->toggles[T_OPT_VIEWER] = 1;
	s->toggles[T_OPT_CALC] = 1;
	s->toggles[T_OPT_PKG] = 1;
	s->toggles[T_OPT_NETTOOLS] = 1;
	s->toggles[T_SEARCH_HIGHLIGHTS] = 1;
	s->toggles[T_PRIV_GENERAL] = 1;
	s->toggles[T_PRIV_DIAG] = 1;
	s->toggles[T_PRIV_ACCOUNT] = 1;
	s->toggles[T_DEV_MOUSE] = 1;
	s->toggles[T_DEV_TYPING] = 1;
	s->toggles[T_DEV_USB] = 1;
	s->toggles[T_PERS_DESKTOP_ICONS] = 1;
	s->toggles[T_ACCT_SYNC] = 1;
	s->toggles[T_UPD_AUTO] = 1;
	s->power_screen_min = 10;
	s->power_sleep_min = 30;
	s->focus_mode = 0;
	s->multitask_mode = 1;
	s->project_mode = 0;
}

const char *gui_l(const char *en, const char *zh)
{
	int id = gui_cfg()->language_index;

	if (id == GUI_LANG_ZH_CN)
		return zh;
	if (id != GUI_LANG_EN_US && id != GUI_LANG_EN_GB) {
		const char *t = gui_i18n_lookup(id, en);

		if (t)
			return t;
	}
	return en;
}

int gui_language_zh(void)
{
	return gui_cfg()->language_index == 0;
}

int gui_language_index(void)
{
	return gui_cfg()->language_index;
}

void gui_set_language_index(int index)
{
	struct iron_settings *s = gui_cfg();

	if (index < 0)
		index = 0;
	s->language_index = (u8)index;
	s->language_zh = (u8)(index == 0 ? 1 : 0);
	gui_desktop_invalidate();
	gui_mark_dirty();
}

void gui_set_language(int zh)
{
	gui_set_language_index(zh ? 0 : 2);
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
	return gui_cfg()->theme_dark;
}

void gui_set_theme(int dark)
{
	int i;
	struct iron_settings *s = gui_cfg();

	s->theme_dark = (u8)(dark ? 1 : 0);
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
	return gui_cfg()->clock_24h;
}

void gui_toggle_clock(void)
{
	struct iron_settings *s = gui_cfg();

	s->clock_24h = s->clock_24h ? 0 : 1;
	s->time_short = s->clock_24h ? IO_TIME_SHORT_HM : IO_TIME_SHORT_12H;
	s->time_long = s->clock_24h ? IO_TIME_LONG_HMS : IO_TIME_LONG_12H;
	gui_cfg_apply();
	gui_mark_dirty();
}

void gui_set_clock(int on)
{
	struct iron_settings *s = gui_cfg();

	s->clock_24h = (u8)(on ? 1 : 0);
	gui_mark_dirty();
}

int gui_wallpaper_is_aurora(void)
{
	return gui_cfg()->wallpaper_aurora;
}

void gui_set_wallpaper(int aurora)
{
	struct iron_settings *s = gui_cfg();

	s->wallpaper_aurora = (u8)(aurora ? 1 : 0);
	wallpaper_rebuild();
	gui_desktop_invalidate();
	gui_mark_dirty();
}

int gui_animations_enabled(void)
{
	return gui_cfg()->animations;
}

void gui_set_animations(int on)
{
	gui_cfg()->animations = (u8)(on ? 1 : 0);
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
	gui_cfg()->scale = (u8)(percent >= 125 ? 1 : 0);
	gfx_set_ui_scale(percent);
	font_set_scale(percent);
	gui_relayout();
	gui_mark_dirty();
}

void gui_cycle_accent(void)
{
	struct iron_settings *s = gui_cfg();

	s->accent = (u8)((s->accent + 1) % ACCENT_COUNT);
	gui_desktop_invalidate();
	gui_mark_dirty();
}

void gui_set_accent(int index)
{
	struct iron_settings *s = gui_cfg();

	if (index < 0 || index >= ACCENT_COUNT)
		return;
	s->accent = (u8)index;
	gui_desktop_invalidate();
	gui_mark_dirty();
}

int gui_accent_index(void)
{
	return gui_cfg()->accent;
}

const char *gui_settings_status(void)
{
	return settings_status;
}

void gui_settings_set_status(const char *text)
{
	snprintf(settings_status, sizeof(settings_status), "%s",
		 text ? text : "");
}

void gui_cfg_apply(void)
{
	struct iron_settings *s = gui_cfg();
	struct io_locale_state ls;

	s->language_zh = (u8)(s->language_index == 0 ? 1 : 0);
	s->clock_24h = (u8)(s->time_short != IO_TIME_SHORT_12H ? 1 : 0);
	ls.timezone = s->timezone_index;
	ls.dst_auto = s->dst_auto;
	ls.date_short = s->date_short;
	ls.date_long = s->date_long;
	ls.time_short = s->time_short;
	ls.time_long = s->time_long;
	ls.first_day = s->first_day;
	ls.extra_calendar = s->extra_calendar;
	io_locale_configure(&ls);
	gui_set_theme(s->theme_dark);
	for (int i = 0; i < APP_COUNT; i++) {
		if (gui_apps[i].win)
			gui_apps[i].win->title_bg = COL_TITLE;
	}
	gui_set_ui_scale(s->scale ? 125 : 100);
	gui_desktop_invalidate();
	gui_mark_dirty();
}

int gui_settings_load(void)
{
	struct iron_settings loaded;
	int r;

	gui_cfg_defaults(&cfg);
	cfg_ready = 1;
	r = persist_settings_load(&loaded);
	if (r == 0) {
		if (loaded.language_index >= GUI_LANG_COUNT)
			loaded.language_index = 0;
		if (loaded.timezone_index >= (u16)io_timezone_count)
			loaded.timezone_index = 0;
		if (loaded.region_index >= (u16)io_region_count)
			loaded.region_index = 0;
		if (loaded.preferred_lang_count > GUI_LANG_COUNT)
			loaded.preferred_lang_count = GUI_LANG_COUNT;
		cfg = loaded;
		snprintf(settings_status, sizeof(settings_status),
			 "Loaded from /iron/cfg/settings.bin");
	} else {
		io_print("settings: no valid slot, using defaults\n");
		snprintf(settings_status, sizeof(settings_status),
			 "No saved settings; defaults in use");
	}
	gui_cfg_apply();
	return r;
}

int gui_settings_save(void)
{
	struct iron_settings *s = gui_cfg();
	int r;

	s->language_zh = (u8)(s->language_index == 0 ? 1 : 0);
	r = persist_settings_save(s);
	if (r < 0) {
		snprintf(settings_status, sizeof(settings_status),
			 "Save failed: configuration volume is not writable");
		io_print("settings: save failed\n");
		return -1;
	}
	snprintf(settings_status, sizeof(settings_status),
		 "Saved to /iron/cfg/settings.bin");
	return 0;
}

int gui_settings_commit(void)
{
	int r;

	gui_cfg_apply();
	r = gui_settings_save();
	gui_mark_dirty();
	return r;
}

void gui_settings_reset_defaults(void)
{
	gui_cfg_defaults(&cfg);
	gui_cfg_apply();
	gui_settings_save();
}

int gui_settings_reset(void)
{
	int r = persist_settings_erase();

	if (r < 0)
		return -1;
	gui_settings_reset_defaults();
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
		0x0067c0, 0x7b3fc4, 0x0e7a4a
	};
	struct iron_settings *s = gui_cfg();

	return s->theme_dark ? dark[s->accent % ACCENT_COUNT] :
			       light[s->accent % ACCENT_COUNT];
}

u32 gui_theme_surface(void)
{
	return gui_cfg()->theme_dark ? FLUENT_DARK_SURFACE : 0xf3f3f3;
}

u32 gui_theme_layer(void)
{
	return gui_cfg()->theme_dark ? FLUENT_DARK_LAYER : 0xeaeaea;
}

u32 gui_theme_card(void)
{
	return gui_cfg()->theme_dark ? FLUENT_DARK_CARD : 0xffffff;
}

u32 gui_theme_title(void)
{
	return gui_cfg()->theme_dark ? FLUENT_DARK_TITLE : 0xf3f3f3;
}

u32 gui_theme_stroke(void)
{
	return gui_cfg()->theme_dark ? FLUENT_DARK_STROKE : 0xe5e5e5;
}

u32 gui_theme_divider(void)
{
	return gui_cfg()->theme_dark ? FLUENT_DARK_DIVIDER : 0xe0e0e0;
}

u32 gui_theme_text(void)
{
	return gui_cfg()->theme_dark ? FLUENT_DARK_TEXT : 0x1a1a1a;
}

u32 gui_theme_muted(void)
{
	return gui_cfg()->theme_dark ? FLUENT_DARK_TEXT_SECONDARY : 0x5c5c5c;
}

u32 gui_theme_active_stroke(void)
{
	return gui_cfg()->theme_dark ? 0x5c5c5c : 0xb8b8b8;
}

u32 gui_theme_wall_text(void)
{
	return gui_cfg()->theme_dark ? 0xffffff : 0xffffff;
}

u32 gui_theme_wall_shadow(void)
{
	return gui_cfg()->theme_dark ? 0x0a1018 : 0x163355;
}

u32 gui_theme_hover_tint(void)
{
	return gui_cfg()->theme_dark ? 0xffffff : 0x000000;
}

u32 gui_theme_tile_tint(void)
{
	return 0xffffff;
}

u32 gui_theme_control_fill(void)
{
	return gui_cfg()->theme_dark ? 0x2f2f2f : 0xffffff;
}

u32 gui_theme_control_hover(void)
{
	return gui_cfg()->theme_dark ? 0x3a3a3a : 0xe8e8e8;
}

u32 gui_theme_control_selected(void)
{
	return gui_accent_color();
}
