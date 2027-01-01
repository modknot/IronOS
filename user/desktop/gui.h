/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_GUI_INTERNAL_H
#define _IRONOS_GUI_INTERNAL_H

#include <ironos/io/font.h>
#include <ironos/io/types.h>

#include "gui-tokens.h"

/*
 * Fluent 2 layout tier.  Every metric below is expressed at 100% and
 * rounded through gui_scale_px() at draw time.  Geometry, hit testing and
 * typography therefore share one DPI decision instead of scaling a
 * finished 1280x720 bitmap.
 */
int gui_scale_px(int value);

#define TITLE_H		(gui_scale_px(32))
#define TASKBAR_H	(gui_scale_px(48))

/* Desktop icon grid. */
#define ICON_X		(gui_scale_px(16))
#define ICON_Y		(gui_scale_px(20))
#define ICON_TILE_W	(gui_scale_px(92))
#define ICON_TILE_H	(gui_scale_px(96))
#define ICON_ART	(gui_scale_px(48))

/* Bottom task bar geometry (centered Windows 11 layout). */
#define TB_START_W	(gui_scale_px(40))
#define TB_SEARCH_W	(gui_scale_px(150))
#define TB_PIN_W	(gui_scale_px(40))
#define TB_PIN_STEP	(gui_scale_px(44))

int gui_taskbar_start_x(void);
int gui_taskbar_search_x(void);
int gui_taskbar_pin_x(int i);

/* Start menu geometry. */
#define START_W		(gui_scale_px(560))
#define START_H		(gui_scale_px(600))
#define START_GAP	(gui_scale_px(8))
#define START_RADIUS	(gui_scale_px(FLUENT_RADIUS_OVERLAY))

int gui_start_panel_x(void);
int gui_start_panel_top(void);
int gui_start_tile_rect(int idx, int *x, int *y, int *w, int *h);

#define APP_COUNT 10
#define APP_TERMINAL	0
#define APP_FILES	1
#define APP_SYSTEM	2
#define APP_CLOCK	3
#define APP_NETWORK	4
#define APP_SETTINGS	5
#define APP_EDITOR	6
#define APP_VIEWER	7
#define APP_PACKAGES	8
#define APP_CALCULATOR	9

/* Fluent 2 geometry tokens: controls use 6, overlays 12, cards 10. */
#define RADIUS_SM       (gui_scale_px(FLUENT_RADIUS_CONTROL))
#define WIN_RADIUS      (gui_scale_px(FLUENT_RADIUS_OVERLAY))
#define TASKBAR_RADIUS  (gui_scale_px(FLUENT_RADIUS_OVERLAY))
#define TILE_RADIUS     (gui_scale_px(FLUENT_RADIUS_TILE))

#define COL_WALL_TOP   0x151f2e
#define COL_WALL_BOT   0x0a0e15

/* Theme accessors.  Painters still ask for semantic colours, the settings
 * layer decides whether the neutral ramp is the dark or light variant. */
u32 gui_theme_surface(void);
u32 gui_theme_layer(void);
u32 gui_theme_card(void);
u32 gui_theme_title(void);
u32 gui_theme_stroke(void);
u32 gui_theme_divider(void);
u32 gui_theme_text(void);
u32 gui_theme_muted(void);
u32 gui_theme_active_stroke(void);
u32 gui_theme_wall_text(void);
u32 gui_theme_wall_shadow(void);
u32 gui_theme_hover_tint(void);
u32 gui_theme_tile_tint(void);
u32 gui_theme_control_fill(void);
u32 gui_theme_control_hover(void);
u32 gui_theme_control_selected(void);
u32 gui_accent_color(void);

#define COL_PANEL      gui_theme_surface()
#define COL_PANEL_LINE gui_theme_divider()
#define COL_TITLE      gui_theme_title()
#define COL_BODY       gui_theme_surface()
#define COL_BORDER     gui_theme_stroke()
#define COL_TEXT       gui_theme_text()
#define COL_MUTED      gui_theme_muted()
#define COL_ACCENT     gui_accent_color()
#define COL_PROMPT     gui_accent_color()
#define COL_CLOSE      FLUENT_CRITICAL

const char *gui_l(const char *en, const char *zh);
const char *gui_app_name(int app);
int gui_language_zh(void);
int gui_language_index(void);
void gui_set_language_index(int index);
void gui_set_language(int zh);
int gui_theme_is_dark(void);
void gui_set_theme(int dark);
int gui_clock_is_24h(void);
void gui_toggle_clock(void);
void gui_set_clock(int on);
int gui_wallpaper_is_aurora(void);
void gui_set_wallpaper(int aurora);
int gui_animations_enabled(void);
void gui_set_animations(int on);
int gui_scale_is_large(void);
void gui_set_ui_scale(int percent);
void gui_cycle_accent(void);
void gui_set_accent(int index);
int gui_accent_index(void);
const char *gui_settings_status(void);
int gui_settings_load(void);
int gui_settings_save(void);
int gui_settings_reset(void);


struct window {
	int x, y, w, h;
	const char *title;
	u32 title_bg;
	void (*paint)(const struct window *w);
	int visible;
	int minimized;
	int resizable;
	int app;
};

struct app_entry {
	const char *name;
	struct window *win;
};

extern struct window term_win;
extern struct window files_win;
extern struct window sys_win;
extern struct window clk_win;
extern struct window net_win;
extern struct window set_win;
extern struct window edit_win;
extern struct window view_win;
extern struct window pkg_win;
extern struct window calc_win;

extern struct app_entry gui_apps[APP_COUNT];
extern int gui_start_open;
extern int gui_start_anim;
extern int gui_win_anim[APP_COUNT];
extern int gui_win_close_anim[APP_COUNT];
extern int gui_hover_app;
extern int gui_hover_anim;
extern int gui_hover_zone;

extern int cursor_x;
extern int cursor_y;
extern int cursor_visible;
extern struct window *top_win;

void gui_wm_init(void);
void gui_launch_app(int app);
void gui_redraw(void);
void gui_redraw_region(int x, int y, int w, int h);
void gui_redraw_cursor(void);
void gui_lock_present(void);
void gui_lock_redraw_cursor(void);
void gui_lock_pointer_moved(void);
void gui_lock_click(int x, int y);
void gui_mark_terminal_dirty(void);
void gui_mark_widget_dirty(void);
void gui_mark_cursor_dirty(void);
void gui_mouse_wheel(s8 wheel);
void gui_mouse_abs(int x, int y, u32 buttons_raw);

/* Notification center (gui-notify.c). */
void gui_notify(const char *title, const char *body);
void gui_notify_toggle(void);
int gui_notify_visible(void);
int gui_notify_bell_at(int x, int y);
int gui_notify_click(int x, int y);
void gui_notify_clear(void);
void draw_notifications(void);
void draw_notify_bell(int taskbar_y, int width);

/* Input method (gui-ime.c). */
void gui_ime_toggle(void);
int gui_ime_active(void);
int gui_ime_key(char c);
void gui_ime_paint(void);
void gui_ime_reset(void);
int gui_display_count(void);
void gui_set_display_count(int count);
void gui_desktop_invalidate(void);
void gui_relayout(void);
void gui_fill_circle(int cx, int cy, int r, u32 color);
void gui_ring(int cx, int cy, int r, int t, u32 color);
void gui_circle_outline(int cx, int cy, int r, u32 color);

/* Animation state and clock (gui-anim.c). */
void gui_anim_tick(void);
int gui_anim_active(void);
void gui_window_opened(int app);
void gui_window_close(int app);
void gui_window_closed(int app);
void gui_window_minimize(int app);
void gui_start_set_open(int open);
int gui_start_visible(void);
void gui_hover_set(int app, int zone);
int gui_start_tile_at(int x, int y);
int gui_ease_out(int progress);
int gui_ease_in(int progress);
int gui_start_progress(void);
int gui_hover_progress(void);

/* Fluent material primitives (gui-material.c). */
u32 gui_color_lighten(u32 rgb, int amount);
u32 gui_color_darken(u32 rgb, int amount);
void gui_fill_round_rect(int x, int y, int w, int h, int r, u32 color);
void gui_blend_round_rect(int x, int y, int w, int h, int r, u32 color,
			  u8 alpha);
void gui_fill_round_top_rect(int x, int y, int w, int h, int r, u32 color);
void gui_blend_round_top_rect(int x, int y, int w, int h, int r, u32 color,
			      u8 alpha);
void gui_round_rect_outline(int x, int y, int w, int h, int r, u32 color,
			    int thickness);
void gui_draw_shadow(int x, int y, int w, int h, int r, int spread, u8 alpha);
void gui_vertical_gradient_round_top(int x, int y, int w, int h, int r,
				     u32 top, u32 bottom);
void gui_vertical_gradient_round(int x, int y, int w, int h, int r,
				 u32 top, u32 bottom);
void gui_top_highlight(int x, int y, int w, int r, u8 alpha);
void gui_acrylic_noise(int x, int y, int w, int h, int r, u8 alpha);


void draw_window(const struct window *w);
void draw_wallpaper(void);
void draw_desktop_icons(void);
void draw_taskbar(void);
void draw_start_menu(void);
void draw_cursor(void);
void draw_app_icon(int app, int x, int y, int size);
int gui_settings_click(int x, int y);
void gui_settings_scroll(s8 wheel);
int gui_settings_key(char c);

int wallpaper_init(void);
void wallpaper_draw(void);
void wallpaper_rebuild(void);

void paint_terminal(const struct window *w);
void paint_sysinfo(const struct window *w);
void paint_clock(const struct window *w);
void paint_files(const struct window *w);
void paint_network(const struct window *w);
void paint_settings(const struct window *w);
void paint_editor(const struct window *w);
void paint_viewer(const struct window *w);
void paint_packages(const struct window *w);
void paint_calc(const struct window *w);

struct io_node;
int gui_files_click(int x, int y);
void gui_files_scroll(int delta);
void gui_files_init(void);
int gui_editor_open(struct io_node *file);
int gui_editor_click(int x, int y);
void gui_editor_scroll(int delta);
int gui_editor_insert(const char *text);
int gui_editor_key(char c);
int gui_viewer_open(struct io_node *file);
int gui_viewer_click(int x, int y);
void gui_viewer_scroll(int delta);
int gui_calc_key(char c);
int gui_calc_click(int x, int y);
int gui_pkg_click(int x, int y);
void gui_pkg_scroll(int delta);
void gui_pkg_init(void);

#endif /* _IRONOS_GUI_INTERNAL_H */
