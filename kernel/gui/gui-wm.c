/* SPDX-License-Identifier: GPL-2.0 */

#include <kernel/console.h>
#include <kernel/gfx.h>
#include <kernel/gui.h>
#include <kernel/types.h>

#include "gui.h"

struct window term_win;
struct window files_win;
struct window sys_win;
struct window clk_win;
struct window net_win;
struct window set_win;

struct app_entry gui_apps[APP_COUNT] = {
	{ "Terminal", &term_win },
	{ "Files", &files_win },
	{ "System", &sys_win },
	{ "Clock", &clk_win },
	{ "Network", &net_win },
	{ "Settings", &set_win },
};

struct window *top_win;

static void layout(void);

void gui_launch_app(int app)
{
	if (app < 0 || app >= APP_COUNT)
		return;

	gui_window_opened(app);
	gui_apps[app].win->visible = 1;
	gui_apps[app].win->app = app;
	top_win = gui_apps[app].win;
}

void gui_wm_init(void)
{
	console_register_dirty(gui_mark_dirty);
	console_register_fb(0, 0);
	console_disable_vga();

	layout();
	wallpaper_init();

	gui_mark_dirty();
}

void gui_redraw(void)
{
	struct window *wins[APP_COUNT];
	int i;

	for (i = 0; i < APP_COUNT; i++)
		wins[i] = gui_apps[i].win;

	draw_wallpaper();
	draw_desktop_icons();

	/*
	 * Paint in stacking order: the active window last, otherwise a
	 * dragged window would be covered by the fixed draw order.
	 */
	for (i = 0; i < APP_COUNT; i++) {
		if (wins[i] != top_win)
			draw_window(wins[i]);
	}
	if (top_win)
		draw_window(top_win);

	draw_taskbar();
	if (gui_start_visible())
		draw_start_menu();

	draw_cursor();
	gfx_present();
}

static void layout(void)
{
	int m = gui_scale_px(14);
	int w = (int)gfx_width();
	int h = (int)gfx_height();

	term_win.x = ICON_X + ICON_TILE_W + gui_scale_px(12);
	term_win.y = m;
	term_win.w = (w - term_win.x - m) * 68 / 100;
	term_win.h = h - TASKBAR_H - m * 2;

	sys_win.x = term_win.x + term_win.w + m;
	sys_win.w = w - sys_win.x - m;
	sys_win.y = m;
	sys_win.h = gui_scale_px(300);

	clk_win.x = sys_win.x;
	clk_win.y = sys_win.y + sys_win.h + m;
	clk_win.w = sys_win.w;
	clk_win.h = h - TASKBAR_H - m - clk_win.y;

	files_win.x = term_win.x + gui_scale_px(80);
	files_win.y = m + gui_scale_px(60);
	files_win.w = gui_scale_px(820);
	files_win.h = gui_scale_px(500);

	net_win.x = term_win.x + gui_scale_px(170);
	net_win.y = m + gui_scale_px(120);
	net_win.w = gui_scale_px(660);
	net_win.h = gui_scale_px(440);

	set_win.w = gui_scale_px(600);
	set_win.h = gui_scale_is_large() ? gui_scale_px(528) : gui_scale_px(600);
	if (set_win.h > h - TASKBAR_H - m * 2)
		set_win.h = h - TASKBAR_H - m * 2;
	set_win.x = (w - set_win.w) / 2;
	set_win.y = (h - TASKBAR_H - set_win.h) / 2;
	if (set_win.y < m)
		set_win.y = m;

	term_win.title = "Terminal";
	term_win.title_bg = COL_TITLE;
	term_win.paint = paint_terminal;
	term_win.app = APP_TERMINAL;

	files_win.title = "Files";
	files_win.title_bg = COL_TITLE;
	files_win.paint = paint_files;
	files_win.app = APP_FILES;

	sys_win.title = "System";
	sys_win.title_bg = COL_TITLE;
	sys_win.paint = paint_sysinfo;
	sys_win.app = APP_SYSTEM;

	clk_win.title = "Clock";
	clk_win.title_bg = COL_TITLE;
	clk_win.paint = paint_clock;
	clk_win.app = APP_CLOCK;

	net_win.title = "Network";
	net_win.title_bg = COL_TITLE;
	net_win.paint = paint_network;
	net_win.app = APP_NETWORK;

	set_win.title = "Settings";
	set_win.title_bg = COL_TITLE;
	set_win.paint = paint_settings;
	set_win.app = APP_SETTINGS;
}

void gui_relayout(void)
{
	layout();
	gui_mark_dirty();
}
