/* SPDX-License-Identifier: GPL-2.0 */

#include <ironos/io/console.h>
#include <ironos/io/display.h>
#include <ironos/io/gfx.h>
#include <ironos/io/io.h>
#include <ironos/io/gui.h>
#include <ironos/io/memory.h>
#include <ironos/io/string.h>
#include <ironos/io/time.h>
#include <ironos/io/types.h>

#include "gui.h"
#include "gui-settings.h"
#include "gui-cursor-mask.h"

struct window term_win;
struct window files_win;
struct window sys_win;
struct window clk_win;
struct window net_win;
struct window set_win;
struct window edit_win;
struct window view_win;
struct window pkg_win;
struct window calc_win;

struct app_entry gui_apps[APP_COUNT] = {
	{ "Terminal", &term_win },
	{ "Files", &files_win },
	{ "System", &sys_win },
	{ "Clock", &clk_win },
	{ "Network", &net_win },
	{ "Settings", &set_win },
	{ "Editor", &edit_win },
	{ "Viewer", &view_win },
	{ "Packages", &pkg_win },
	{ "Calculator", &calc_win },
};

struct window *top_win;

static u32 *desktop_cache;
static u32 *scene_cache;
static int cache_ready;
static int desktop_cache_dirty = 1;
static int cached_hover_app = -1;
static int cached_hover_zone;
static int cached_hover_anim = -1;
static int rendered_cursor_x = -1;
static int rendered_cursor_y = -1;
static int lock_scene_valid;
static int lock_rendered_x = -1;
static int lock_rendered_y = -1;
static struct gui_perf_stats perf;

static void layout(void);

static int cursor_rect_margin(void)
{
	return 4;
}

static u64 now_us(void)
{
	return io_jiffies() * 1000ULL;
}

static void copy_rows(u32 *dst, const u32 *src, int x, int y, int w, int h)
{
	int width = (int)gfx_width();
	int yy;

	for (yy = 0; yy < h; yy++)
		memcpy(dst + (u64)(y + yy) * width + x,
		       src + (u64)(y + yy) * width + x,
		       (u64)w * sizeof(u32));
}

static void clamp_rect(int *x, int *y, int *w, int *h)
{
	int sw = (int)gfx_width();
	int sh = (int)gfx_height();

	if (*x < 0) {
		*w += *x;
		*x = 0;
	}
	if (*y < 0) {
		*h += *y;
		*y = 0;
	}
	if (*x + *w > sw)
		*w = sw - *x;
	if (*y + *h > sh)
		*h = sh - *y;
	if (*w < 0)
		*w = 0;
	if (*h < 0)
		*h = 0;
}

static int alloc_caches(void)
{
	u64 bytes = (u64)gfx_width() * gfx_height() * sizeof(u32);
	u32 pages = (u32)((bytes + IO_PAGE_SIZE - 1) >> IO_PAGE_SHIFT);
	u64 desktop_phys;
	u64 scene_phys;

	if (cache_ready)
		return 0;
	if (!gfx_backed())
		return -1;
	desktop_phys = io_pages_alloc(pages);
	scene_phys = io_pages_alloc(pages);
	if (!desktop_phys || !scene_phys)
		return -1;
	desktop_cache = (u32 *)(uintptr_t)desktop_phys;
	scene_cache = (u32 *)(uintptr_t)scene_phys;
	cache_ready = 1;
	desktop_cache_dirty = 1;
	rendered_cursor_x = -1;
	rendered_cursor_y = -1;
	return 0;
}

static void paint_desktop_layers(void)
{
	struct window *wins[APP_COUNT];
	int i;

	for (i = 0; i < APP_COUNT; i++)
		wins[i] = gui_apps[i].win;

	draw_wallpaper();
	draw_desktop_icons();

	for (i = 0; i < APP_COUNT; i++) {
		if (wins[i] != top_win)
			draw_window(wins[i]);
	}
	if (top_win)
		draw_window(top_win);

	draw_taskbar();
	if (gui_start_visible())
		draw_start_menu();
	draw_notifications();
	gui_ime_paint();
}

static void rebuild_desktop_cache(void)
{
	int w = (int)gfx_width();
	int h = (int)gfx_height();

	gfx_set_clip(0, 0, w, h);
	draw_wallpaper();
	draw_desktop_icons();
	desktop_cache_dirty = 0;
	cached_hover_app = gui_hover_app;
	cached_hover_zone = gui_hover_zone;
	cached_hover_anim = gui_hover_progress();
}

static int hover_cache_changed(void)
{
	return cached_hover_app != gui_hover_app ||
	       cached_hover_zone != gui_hover_zone ||
	       cached_hover_anim != gui_hover_progress();
}

int gui_display_count(void)
{
	struct io_display disp;

	if (io_display_info(&disp) < 0)
		return 1;
	return disp.monitors > 1 ? (int)disp.monitors : 1;
}

void gui_set_display_count(int count)
{
	(void)count;
}

void gui_desktop_invalidate(void)
{
	desktop_cache_dirty = 1;
}

void gui_wm_init(void)
{
	io_console_register_dirty(gui_mark_terminal_dirty);
	io_console_register_frame(0, 0);
	io_console_disable_vga();

	layout();
	gui_files_init();
	gui_pkg_init();
	wallpaper_init();
	alloc_caches();
	gui_login_init();

	gui_mark_dirty();
}

void gui_redraw(void)
{
	u64 start = now_us();
	u64 elapsed;

	gfx_set_clip(0, 0, (int)gfx_width(), (int)gfx_height());
	if (alloc_caches() == 0) {
		if (desktop_cache_dirty || hover_cache_changed())
			rebuild_desktop_cache();
		copy_rows(gfx_back_buffer(), desktop_cache, 0, 0,
			  (int)gfx_width(), (int)gfx_height());
		paint_desktop_layers();
		copy_rows(scene_cache, gfx_back_buffer(), 0, 0,
			  (int)gfx_width(), (int)gfx_height());
		draw_cursor();
		gfx_present();
		rendered_cursor_x = cursor_x;
		rendered_cursor_y = cursor_y;
	} else {
		paint_desktop_layers();
		draw_cursor();
		gfx_present();
		rendered_cursor_x = cursor_x;
		rendered_cursor_y = cursor_y;
	}

	elapsed = now_us() - start;
	perf.full_frames++;
	perf.full_us_total += elapsed;
	perf.last_full_us = elapsed;
}

void gui_redraw_region(int x, int y, int w, int h)
{
	int old_x0;
	int old_y0;
	int old_w;
	int old_h;
	int m = cursor_rect_margin();
	u64 start;
	u64 elapsed;
	int ocx0, ocy0, ocx1, ocy1;
	int cx0, cy0, cx1, cy1;

	if (!cache_ready || desktop_cache_dirty || hover_cache_changed()) {
		gui_redraw();
		return;
	}

	start = now_us();
	clamp_rect(&x, &y, &w, &h);
	if (w <= 0 || h <= 0)
		return;

	/* Remove the previous cursor from the back buffer first. */
	if (rendered_cursor_x >= 0) {
		old_x0 = rendered_cursor_x - m;
		old_y0 = rendered_cursor_y - m;
		old_w = CURSOR_MASK_SIZE + m * 2;
		old_h = CURSOR_MASK_SIZE + m * 2;
		clamp_rect(&old_x0, &old_y0, &old_w, &old_h);
		if (old_w > 0 && old_h > 0)
			copy_rows(gfx_back_buffer(), scene_cache, old_x0, old_y0,
				  old_w, old_h);
	}

	copy_rows(gfx_back_buffer(), desktop_cache, x, y, w, h);

	gfx_clip_bounds(&ocx0, &ocy0, &ocx1, &ocy1);
	cx0 = x > ocx0 ? x : ocx0;
	cy0 = y > ocy0 ? y : ocy0;
	cx1 = x + w < ocx1 ? x + w : ocx1;
	cy1 = y + h < ocy1 ? y + h : ocy1;
	gfx_set_clip_bounds(cx0, cy0, cx1, cy1);
	{
		struct window *wins[APP_COUNT];
		int i;

		for (i = 0; i < APP_COUNT; i++)
			wins[i] = gui_apps[i].win;
		for (i = 0; i < APP_COUNT; i++) {
			if (wins[i] != top_win)
				draw_window(wins[i]);
		}
		if (top_win)
			draw_window(top_win);
		draw_taskbar();
		if (gui_start_visible())
			draw_start_menu();
		draw_notifications();
		gui_ime_paint();
	}
	gfx_set_clip_bounds(ocx0, ocy0, ocx1, ocy1);

	copy_rows(scene_cache, gfx_back_buffer(), x, y, w, h);
	draw_cursor();

	gfx_present_rect(x, y, w, h);
	if (rendered_cursor_x >= 0) {
		old_x0 = rendered_cursor_x - m;
		old_y0 = rendered_cursor_y - m;
		gfx_present_rect(old_x0, old_y0, CURSOR_MASK_SIZE + m * 2,
				 CURSOR_MASK_SIZE + m * 2);
	}
	if (rendered_cursor_x != cursor_x || rendered_cursor_y != cursor_y)
		gfx_present_rect(cursor_x - m, cursor_y - m,
				 CURSOR_MASK_SIZE + m * 2,
				 CURSOR_MASK_SIZE + m * 2);
	rendered_cursor_x = cursor_x;
	rendered_cursor_y = cursor_y;

	elapsed = now_us() - start;
	perf.region_frames++;
	perf.region_us_total += elapsed;
	perf.last_region_us = elapsed;
}

void gui_redraw_cursor(void)
{
	int m = cursor_rect_margin();
	int ox;
	int oy;
	int ow = CURSOR_MASK_SIZE + m * 2;
	int oh = CURSOR_MASK_SIZE + m * 2;

	if (!cache_ready || desktop_cache_dirty || rendered_cursor_x < 0) {
		gui_redraw();
		return;
	}
	if (rendered_cursor_x == cursor_x && rendered_cursor_y == cursor_y)
		return;

	ox = rendered_cursor_x - m;
	oy = rendered_cursor_y - m;
	clamp_rect(&ox, &oy, &ow, &oh);
	if (ow > 0 && oh > 0) {
		copy_rows(gfx_back_buffer(), scene_cache, ox, oy, ow, oh);
		gfx_present_rect(ox, oy, ow, oh);
	}
	ox = cursor_x - m;
	oy = cursor_y - m;
	ow = CURSOR_MASK_SIZE + m * 2;
	oh = CURSOR_MASK_SIZE + m * 2;
	clamp_rect(&ox, &oy, &ow, &oh);
	if (ow > 0 && oh > 0) {
		copy_rows(gfx_back_buffer(), scene_cache, ox, oy, ow, oh);
		draw_cursor();
		gfx_present_rect(ox, oy, ow, oh);
	}
	rendered_cursor_x = cursor_x;
	rendered_cursor_y = cursor_y;
	perf.cursor_frames++;
}

/*
 * Gate screens (lock, sign-in, first-boot setup) replace the desktop scene
 * while the desktop cache stays frozen.  gui_lock_present() snapshots the
 * freshly painted scene into scene_cache before compositing the pointer, so
 * pointer motion can reuse the same restore/draw/present path as the
 * desktop without repainting the blurred card.
 */
void gui_lock_present(void)
{
	int w = (int)gfx_width();
	int h = (int)gfx_height();

	if (alloc_caches() == 0) {
		copy_rows(scene_cache, gfx_back_buffer(), 0, 0, w, h);
		draw_cursor();
		gfx_present();
		lock_rendered_x = cursor_x;
		lock_rendered_y = cursor_y;
		lock_scene_valid = 1;
		return;
	}
	draw_cursor();
	gfx_present();
	lock_scene_valid = 0;
	lock_rendered_x = -1;
	lock_rendered_y = -1;
}

void gui_lock_redraw_cursor(void)
{
	int m = cursor_rect_margin();
	int ox;
	int oy;
	int ow = CURSOR_MASK_SIZE + m * 2;
	int oh = CURSOR_MASK_SIZE + m * 2;

	if (!lock_scene_valid || lock_rendered_x < 0) {
		gui_lock_paint();
		return;
	}
	if (lock_rendered_x == cursor_x && lock_rendered_y == cursor_y)
		return;

	ox = lock_rendered_x - m;
	oy = lock_rendered_y - m;
	clamp_rect(&ox, &oy, &ow, &oh);
	if (ow > 0 && oh > 0) {
		copy_rows(gfx_back_buffer(), scene_cache, ox, oy, ow, oh);
		gfx_present_rect(ox, oy, ow, oh);
	}
	ox = cursor_x - m;
	oy = cursor_y - m;
	ow = CURSOR_MASK_SIZE + m * 2;
	oh = CURSOR_MASK_SIZE + m * 2;
	clamp_rect(&ox, &oy, &ow, &oh);
	if (ow > 0 && oh > 0) {
		copy_rows(gfx_back_buffer(), scene_cache, ox, oy, ow, oh);
		draw_cursor();
		gfx_present_rect(ox, oy, ow, oh);
	}
	lock_rendered_x = cursor_x;
	lock_rendered_y = cursor_y;
	perf.cursor_frames++;
}

void gui_perf_read(struct gui_perf_stats *out)
{
	if (!out)
		return;
	*out = perf;
	(void)io_desktop_cmd(IO_DESKTOP_CMD_PERF, &perf, NULL, 0);
}

void gui_launch_app(int app)
{
	if (app < 0 || app >= APP_COUNT)
		return;

	gui_window_opened(app);
	gui_apps[app].win->visible = 1;
	gui_apps[app].win->minimized = 0;
	gui_apps[app].win->app = app;
	top_win = gui_apps[app].win;
}

void gui_window_minimize(int app)
{
	struct window *win;

	if (app < 0 || app >= APP_COUNT)
		return;
	win = gui_apps[app].win;
	if (!win || !win->visible)
		return;
	win->minimized = 1;
	if (top_win == win) {
		top_win = 0;
		for (int i = 0; i < APP_COUNT; i++) {
			struct window *other = gui_apps[i].win;

			if (other && other->visible && !other->minimized)
				top_win = other;
		}
	}
}

static void layout(void)
{
	int m = gui_scale_px(14);
	int w = (int)gfx_width();
	int h = (int)gfx_height();

	term_win.x = ICON_X + 2 * ICON_TILE_W + gui_scale_px(16);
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

	set_win.w = gui_scale_px(SET_WIN_W);
	set_win.h = gui_scale_px(SET_WIN_H);
	if (set_win.w > w - m * 2)
		set_win.w = w - m * 2;
	if (set_win.h > h - TASKBAR_H - m * 2)
		set_win.h = h - TASKBAR_H - m * 2;
	set_win.x = (w - set_win.w) / 2;
	set_win.y = (h - TASKBAR_H - set_win.h) / 2;
	if (set_win.y < m)
		set_win.y = m;

	for (int i = 0; i < APP_COUNT; i++)
		gui_apps[i].win->resizable = 1;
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

	edit_win.x = files_win.x + gui_scale_px(70);
	edit_win.y = m + gui_scale_px(80);
	edit_win.w = gui_scale_px(680);
	edit_win.h = gui_scale_px(460);
	edit_win.title = "Editor";
	edit_win.title_bg = COL_TITLE;
	edit_win.paint = paint_editor;
	edit_win.app = APP_EDITOR;

	view_win.x = net_win.x + gui_scale_px(60);
	view_win.y = m + gui_scale_px(90);
	view_win.w = gui_scale_px(600);
	view_win.h = gui_scale_px(460);
	view_win.title = "Viewer";
	view_win.title_bg = COL_TITLE;
	view_win.paint = paint_viewer;
	view_win.app = APP_VIEWER;

	pkg_win.x = files_win.x + gui_scale_px(100);
	pkg_win.y = m + gui_scale_px(100);
	pkg_win.w = gui_scale_px(620);
	pkg_win.h = gui_scale_px(440);
	pkg_win.title = "Packages";
	pkg_win.title_bg = COL_TITLE;
	pkg_win.paint = paint_packages;
	pkg_win.app = APP_PACKAGES;

	calc_win.w = gui_scale_px(348);
	calc_win.h = gui_scale_px(456);
	calc_win.x = (w - calc_win.w) / 2;
	calc_win.y = (h - TASKBAR_H - calc_win.h) / 2;
	if (calc_win.y < m)
		calc_win.y = m;
	calc_win.title = "Calculator";
	calc_win.title_bg = COL_TITLE;
	calc_win.paint = paint_calc;
	calc_win.app = APP_CALCULATOR;
}

void gui_relayout(void)
{
	layout();
	gui_desktop_invalidate();
	gui_mark_dirty();
}