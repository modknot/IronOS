/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_GUI_SETTINGS_H
#define _IRONOS_GUI_SETTINGS_H

#include <ironos/io/persist.h>
#include <ironos/io/types.h>

#include "gui.h"

/* Persisted UI preference slots (bytes in iron_settings.toggles). */
enum {
	T_NOTIF_MASTER = 0, T_NOTIF_BANNER, T_NOTIF_ACTION, T_NOTIF_LOCK,
	T_NOTIF_TIPS,
	T_FOCUS_RULE_TIME = 5, T_FOCUS_RULE_DUP,
	T_STORAGE_SENSE = 7,
	T_TABLET_MODE = 8, T_TABLET_HIDE,
	T_MULTI_SNAP = 10, T_MULTI_DESKTOP, T_MULTI_TIMELINE,
	T_PROJECT_PIN = 13, T_PROJECT_NOTIFY,
	T_SHARED_NEARBY = 15, T_SHARED_SYNC,
	T_CLIP_HISTORY = 17, T_CLIP_SYNC,
	T_REMOTE_RDP = 19, T_REMOTE_NLA,
	T_OPT_TERMINAL = 21, T_OPT_EDITOR, T_OPT_VIEWER, T_OPT_CALC,
	T_OPT_PKG, T_OPT_NETTOOLS,
	T_ACC_NARRATOR = 27, T_ACC_MAGNIFIER, T_ACC_CONTRAST, T_ACC_CAPTIONS,
	T_SEARCH_HIGHLIGHTS = 31, T_SEARCH_CLOUD, T_SEARCH_FILES,
	T_PRIV_GENERAL = 34, T_PRIV_DIAG, T_PRIV_LOCATION, T_PRIV_CAMERA,
	T_PRIV_MIC, T_PRIV_ADS, T_PRIV_BACKGROUND, T_PRIV_ACCOUNT,
	T_PRIV_CONTACTS, T_PRIV_CALENDAR, T_PRIV_EMAIL,
	T_DEV_BLUETOOTH = 45, T_DEV_PRINTERS, T_DEV_MOUSE, T_DEV_TOUCHPAD,
	T_DEV_TYPING, T_DEV_AUTOPLAY, T_DEV_USB,
	T_PERS_TRANSPARENCY = 52, T_PERS_DESKTOP_ICONS, T_PERS_TASKBAR_WIDGETS,
	T_APPS_BACKGROUND = 55, T_APPS_STARTUP, T_APPS_WEB,
	T_ACCT_SYNC = 58, T_ACCT_PIN, T_ACCT_DYNAMIC_LOCK,
	T_UPD_AUTO = 61, T_UPD_METERED, T_UPD_RESTART
};

enum settings_section {
	SEC_SYSTEM = 0,
	SEC_DEVICES,
	SEC_NETWORK,
	SEC_PERSONALIZATION,
	SEC_APPS,
	SEC_ACCOUNTS,
	SEC_TIME_LANG,
	SEC_ACCESSIBILITY,
	SEC_SEARCH,
	SEC_PRIVACY,
	SEC_UPDATE,
	SEC_COUNT
};

enum settings_page {
	PAGE_HOME = 0,
	PAGE_SYSTEM_MENU,
	PAGE_SYSTEM_NOTIFICATIONS,
	PAGE_SYSTEM_FOCUS,
	PAGE_SYSTEM_POWER,
	PAGE_SYSTEM_STORAGE,
	PAGE_SYSTEM_TABLET,
	PAGE_SYSTEM_MULTITASK,
	PAGE_SYSTEM_PROJECT,
	PAGE_SYSTEM_SHARED,
	PAGE_SYSTEM_COMPONENTS,
	PAGE_SYSTEM_CLIPBOARD,
	PAGE_SYSTEM_REMOTE,
	PAGE_SYSTEM_OPTIONAL,
	PAGE_SYSTEM_INFO,
	PAGE_DEVICES,
	PAGE_NETWORK,
	PAGE_PERSONALIZATION,
	PAGE_APPS,
	PAGE_ACCOUNTS,
	PAGE_TIME_LANG,
	PAGE_DATE_TIME,
	PAGE_REGION,
	PAGE_LANGUAGE,
	PAGE_ACCESSIBILITY,
	PAGE_SEARCH,
	PAGE_PRIVACY,
	PAGE_UPDATE,
	PAGE_DATE_CUSTOM,
	PAGE_DATE_ADVANCED,
	PAGE_LANG_MANAGE,
	PAGE_LANG_KEYBOARD,
	PAGE_LANG_SYNC,
	PAGE_COUNT
};

enum settings_overlay {
	OV_NONE = 0,
	OV_REGION,
	OV_TIMEZONE,
	OV_EXTRA_CAL,
	OV_LANG_DISPLAY,
	OV_LANG_ADD,
	OV_REGION_FORMAT,
	OV_SHORT_DATE,
	OV_LONG_DATE,
	OV_SHORT_TIME,
	OV_LONG_TIME,
	OV_FIRST_DAY,
	OV_SLEEP_SCREEN,
	OV_SLEEP,
	OV_FOCUS_MODE,
	OV_PROJECT_MODE,
	OV_PAGE_SEARCH
};

#define SET_WIN_W	900
#define SET_WIN_H	620
#define SET_SIDEBAR_W	230
#define SET_ITEM_H	38
#define SET_CONTROL_H	64
#define SET_CARD_RADIUS	8
#define SET_LIST_MAX	20

struct set_hit {
	int kind;	/* 1 toggle, 2 choice/action row, 3 button, 4 back, 5 link */
	int id;
	int param;
	int x, y, w, h;
};

struct gui_set_state {
	int page;
	int sidebar_scroll;
	int content_scroll;
	int overlay;
	int overlay_scroll;
	int overlay_sel;
	char overlay_query[32];
	char toast[96];
	u32 toast_ms;
	int manual_open;
	int manual_field;	/* 0..5 y,m,d,h,min,sec */
	int manual_vals[6];
	int format_sel;		/* 0 short date,1 long date,2 short time,3 long time */
	int sub_tab;
};

extern struct gui_set_state gui_set;

struct iron_settings *gui_cfg(void);
void gui_cfg_defaults(struct iron_settings *s);
void gui_cfg_apply(void);
int gui_settings_commit(void);
int gui_settings_save(void);
int gui_settings_load(void);
void gui_settings_reset_defaults(void);
void gui_settings_set_status(const char *text);

/* Shared window metrics. */
int gui_settings_sidebar_w(void);
int gui_settings_content_x(void);
int gui_settings_content_y(void);
int gui_settings_content_w(void);
int gui_settings_content_h(void);

/* Controls and generic pages (gui-settings-controls.c). */
void draw_settings_back_button(int x, int y, int hover);
void draw_settings_card(int x, int y, int w, int h);
void draw_settings_toggle_row(int x, int y, int w, int h, const char *title,
			      const char *desc, int on, int hover);
void draw_settings_link_row(int x, int y, int w, int h, const char *title,
			    const char *desc, const char *value, int hover);
void draw_settings_section_label(int x, int y, const char *text);
void draw_settings_button(int x, int y, int w, int h, const char *label,
			  int primary, int hover);
void draw_settings_switch(int x, int y, int on, int hover);
int settings_in_rect(int x, int y, int rx, int ry, int rw, int rh);
void settings_notify(const char *text);
void draw_settings_toast(const struct window *w);
int settings_handle_overlay_click(int x, int y);
int settings_handle_overlay_key(char c);
int settings_overlay_count(void);
int settings_overlay_visible(void);
void paint_settings_overlay(const struct window *w);
void settings_open_overlay(int kind);
const char *settings_lang_name(int id, int zh);
const char *settings_lang_native(int id);
int settings_lang_count(void);
int settings_lang_installed(int id);
const char *settings_region_format_name(const struct iron_settings *s, int zh);
void settings_region_apply_recommended(struct iron_settings *s, int region_idx);
int settings_lang_id_at(int i);

/* Time and language pages (gui-settings-time.c). */
void paint_set_time_lang(const struct window *w);
void paint_set_date_time(const struct window *w);
void paint_set_region(const struct window *w);
void paint_set_language(const struct window *w);
void paint_set_date_custom(const struct window *w);
void paint_set_date_advanced(const struct window *w);
void paint_set_lang_manage(const struct window *w);
int click_set_time_lang(int x, int y);
int click_set_date_time(int x, int y);
int click_set_region(int x, int y);
int click_set_language(int x, int y);
int click_set_date_custom(int x, int y);
int click_set_date_advanced(int x, int y);
int click_set_lang_manage(int x, int y);
void settings_sync_ntp(void);
void settings_close_manual(void);
void settings_open_manual(void);
int settings_manual_click(int x, int y);
void settings_manual_draw(const struct window *w);
int settings_manual_key(char c);
void settings_manual_adjust(int field, int delta);

/* System subpages and other categories (gui-settings-pages.c). */
void paint_set_generic(const struct window *w, int page);
int click_set_generic(int x, int y, int page);
void paint_set_system_menu(const struct window *w);
int click_set_system_menu(int x, int y);
void paint_set_system_info(const struct window *w);
int click_set_system_info(int x, int y);
void paint_set_storage(const struct window *w);
int click_set_storage(int x, int y);
void paint_set_components(const struct window *w);
int click_set_components(int x, int y);

/* Navigation helpers (gui-panel-settings.c). */
int settings_page_parent(int page);
int settings_page_section(int page);
const char *settings_page_title_en(int page);
const char *settings_page_title_zh(int page);
void settings_goto(int page);
void settings_refresh_layout(void);
int settings_page_scroll_limit(int page);
int settings_page_content_height(int page);
void settings_tick(void);
void settings_reset_state(void);

#endif
