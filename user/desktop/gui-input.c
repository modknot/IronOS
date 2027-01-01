/* SPDX-License-Identifier: GPL-2.0 */

#include <ironos/io/io.h>
#include <ironos/io/gfx.h>
#include <ironos/io/gui.h>
#include <ironos/io/types.h>

#include "gui.h"

int cursor_x = 820;
int cursor_y = 480;
int cursor_visible = 1;

static int dragging;
static int drag_dx;
static int drag_dy;
static int resizing;
static int resize_dx;
static int resize_dy;
static struct window *drag_win;

/* Provided by the shell command table; linked from shell-cmds.c. */

/* Returns the topmost visible window containing (x, y), or NULL. */
static struct window *hit(int x, int y)
{
	struct window *order[APP_COUNT];
	int i;
	int n = 0;

	if (top_win)
		order[n++] = top_win;
	for (i = 0; i < APP_COUNT; i++) {
		if (gui_apps[i].win != top_win)
			order[n++] = gui_apps[i].win;
	}

	for (i = 0; i < n; i++) {
		struct window *w = order[i];

		if (!w->visible || w->minimized)
			continue;
		if (x >= w->x && x < w->x + w->w && y >= w->y && y < w->y + w->h)
			return w;
	}

	return 0;
}

static int point_in_close(const struct window *w, int x, int y)
{
	return x >= w->x + w->w - gui_scale_px(40) &&
	       x < w->x + w->w - gui_scale_px(8) &&
	       y >= w->y + gui_scale_px(4) &&
	       y < w->y + gui_scale_px(24);
}

static int point_in_minimize(const struct window *w, int x, int y)
{
	return x >= w->x + w->w - gui_scale_px(72) &&
	       x < w->x + w->w - gui_scale_px(40) &&
	       y >= w->y + gui_scale_px(4) &&
	       y < w->y + gui_scale_px(24);
}

static int point_in_resize(const struct window *w, int x, int y)
{
	int grip = gui_scale_px(18);

	return w->resizable &&
	       x >= w->x + w->w - grip && x < w->x + w->w &&
	       y >= w->y + w->h - grip && y < w->y + w->h;
}

static int point_in_start_button(int x, int y)
{
	int h = (int)gfx_height();

	int sx = gui_taskbar_start_x();

	return x >= sx && x < sx + TB_START_W &&
	       y >= h - TASKBAR_H + gui_scale_px(4) &&
	       y < h - gui_scale_px(4);
}

static int point_in_search(int x, int y)
{
	int h = (int)gfx_height();

	int sx = gui_taskbar_search_x();

	return x >= sx && x < sx + TB_SEARCH_W &&
	       y >= h - TASKBAR_H + gui_scale_px(8) &&
	       y < h - TASKBAR_H + gui_scale_px(40);
}

static int taskbar_app_at(int x, int y)
{
	int h = (int)gfx_height();
	int i;

	if (y < h - TASKBAR_H + gui_scale_px(6) || y >= h - gui_scale_px(2))
		return -1;

	for (i = 0; i < APP_COUNT; i++) {
		int ax = gui_taskbar_pin_x(i);

		if (x >= ax && x < ax + TB_PIN_W)
			return i;
	}

	return -1;
}

static int desktop_icon_at(int x, int y)
{
	int i;

	for (i = 0; i < APP_COUNT; i++) {
		int col = i / 6;
		int row = i % 6;
		int iy = ICON_Y + row * ICON_TILE_H;
		int ix = ICON_X + col * (ICON_TILE_W + gui_scale_px(8));

		if (x >= ix && x < ix + ICON_TILE_W &&
		    y >= iy && y < iy + ICON_TILE_H)
			return i;
	}

	return -1;
}

int gui_start_tile_at(int x, int y)
{
	int i;

	for (i = 0; i < APP_COUNT + 4; i++) {
		int tx, ty, tw, th;

		if (!gui_start_tile_rect(i, &tx, &ty, &tw, &th))
			continue;
		if (x >= tx && x < tx + tw && y >= ty && y < ty + th)
			return i;
	}
	return -1;
}

void gui_mouse_wheel(s8 wheel)
{
	struct window *w;

	if (!wheel || gui_is_locked() || gui_start_open)
		return;
	w = hit(cursor_x, cursor_y);
	if (!w)
		return;
	top_win = w;
	if (w->app == APP_FILES)
		gui_files_scroll(wheel);
	else if (w->app == APP_EDITOR)
		gui_editor_scroll(wheel);
	else if (w->app == APP_VIEWER)
		gui_viewer_scroll(wheel);
	else if (w->app == APP_PACKAGES)
		gui_pkg_scroll(wheel);
	else if (w->app == APP_SETTINGS)
		gui_settings_scroll(wheel);
}

static u8 lock_prev_buttons;

/*
 * Pointer events keep flowing while a gate screen owns the display: the
 * pointer moves over the card and a left click is forwarded as a hit test.
 * Wheel motion is ignored on gates.
 */
static void gui_lock_mouse(int nx, int ny, u32 buttons_raw)
{
	u8 buttons = (u8)(buttons_raw & 0xff);

	if (nx < 0)
		nx = 0;
	if (ny < 0)
		ny = 0;
	if (nx > (int)gfx_width() - 1)
		nx = (int)gfx_width() - 1;
	if (ny > (int)gfx_height() - 1)
		ny = (int)gfx_height() - 1;
	if (nx != cursor_x || ny != cursor_y) {
		cursor_x = nx;
		cursor_y = ny;
		gui_lock_pointer_moved();
	}
	if ((buttons & 1) && !(lock_prev_buttons & 1))
		gui_lock_click(cursor_x, cursor_y);
	lock_prev_buttons = buttons;
}

void gui_mouse_abs(int x, int y, u32 buttons_raw)
{
	if (gui_is_locked()) {
		gui_lock_mouse(x, y, buttons_raw);
		return;
	}
	if (x < 0)
		x = 0;
	if (y < 0)
		 y = 0;
	if (x > (int)gfx_width() - 1)
		x = (int)gfx_width() - 1;
	if (y > (int)gfx_height() - 1)
		y = (int)gfx_height() - 1;
	cursor_x = x;
	cursor_y = y;
	gui_mouse_event(0, 0, buttons_raw);
}

void gui_mouse_event(s8 dx, s8 dy, u32 buttons_raw)
{
	u8 buttons = (u8)(buttons_raw & 0xff);
	s8 wheel = (s8)((buttons_raw >> 8) & 0xff);
	int nx;
	int ny;
	int oldx = cursor_x;
	int oldy = cursor_y;

	if (gui_is_locked()) {
		gui_lock_mouse(cursor_x + dx, cursor_y + dy, buttons_raw);
		return;
	}
	int old_hover_app = gui_hover_app;
	int old_hover_zone = gui_hover_zone;
	static u8 prev_buttons;
	u8 old_buttons = prev_buttons;
	int full_redraw = 0;

	/*
	 * The compositor paints device pixels now.  PS/2 delta counts are
	 * already device pixels, so there is no logical-canvas division.
	 */
	nx = cursor_x + dx;
	ny = cursor_y + dy;

	if (nx < 0)
		nx = 0;
	if (ny < 0)
		ny = 0;
	if (nx > (int)gfx_width() - 1)
		nx = (int)gfx_width() - 1;
	if (ny > (int)gfx_height() - 1)
		ny = (int)gfx_height() - 1;

	cursor_x = nx;
	cursor_y = ny;

	if (wheel && !(buttons & 1)) {
		gui_mouse_wheel(wheel);
		prev_buttons = buttons;
		return;
	}

	if ((buttons & 1) && !(prev_buttons & 1)) {
		int h = (int)gfx_height();

		if (gui_notify_bell_at(cursor_x, cursor_y)) {
			gui_notify_toggle();
			dragging = 0;
			prev_buttons = buttons;
			gui_mark_dirty();
			return;
		}
		if (gui_notify_click(cursor_x, cursor_y)) {
			prev_buttons = buttons;
			gui_mark_dirty();
			return;
		}
		if (cursor_y >= h - TASKBAR_H) {
			int app;

			if (point_in_start_button(cursor_x, cursor_y)) {
				gui_start_set_open(!gui_start_open);
			} else if (point_in_search(cursor_x, cursor_y)) {
				gui_start_set_open(1);
			} else {
				app = taskbar_app_at(cursor_x, cursor_y);
				if (app >= 0) {
					struct window *tw = gui_apps[app].win;

					if (tw->visible && tw->minimized) {
						tw->minimized = 0;
						top_win = tw;
					} else if (tw->visible && top_win == tw) {
						gui_window_minimize(app);
					} else {
						gui_launch_app(app);
					}
				}
				else if (cursor_x >= (int)gfx_width() -
						     gui_scale_px(124))
					gui_launch_app(3);
				gui_start_set_open(0);
			}
			dragging = 0;
			prev_buttons = buttons;
			gui_mark_dirty();
			return;
		}

		if (gui_start_open) {
			int tile = gui_start_tile_at(cursor_x, cursor_y);

			if (tile >= 0) {
				if (tile < APP_COUNT) {
					gui_launch_app(tile);
				} else if (tile == APP_COUNT) {
					io_power(IO_POWER_OFF);
				} else {
					static const int rec[3] = {
						APP_TERMINAL, APP_FILES,
						APP_SETTINGS
					};
					int k = tile - (APP_COUNT + 1);

					if (k >= 0 && k < 3)
						gui_launch_app(rec[k]);
				}
			}
			gui_start_set_open(0);
			prev_buttons = buttons;
			gui_mark_dirty();
			return;
		}

		{
			struct window *w = hit(cursor_x, cursor_y);

			if (!w) {
				int icon = desktop_icon_at(cursor_x, cursor_y);

				if (icon >= 0) {
					gui_launch_app(icon);
					prev_buttons = buttons;
					gui_mark_dirty();
					return;
				}
			}
			if (w) {
				top_win = w;
				if (point_in_close(w, cursor_x, cursor_y)) {
					gui_window_close(w->app);
				} else if (point_in_minimize(w, cursor_x, cursor_y)) {
					gui_window_minimize(w->app);
				} else if (point_in_resize(w, cursor_x, cursor_y)) {
					resizing = 1;
					drag_win = w;
					resize_dx = w->x + w->w - cursor_x;
					resize_dy = w->y + w->h - cursor_y;
				} else if (w->app == APP_SETTINGS &&
					   gui_settings_click(cursor_x, cursor_y)) {
					/* Settings control consumed the click. */
				} else if (w->app == APP_FILES &&
					   gui_files_click(cursor_x, cursor_y)) {
					/* File manager action consumed the click. */
				} else if (w->app == APP_EDITOR &&
					   gui_editor_click(cursor_x, cursor_y)) {
					/* Editor toolbar consumed the click. */
				} else if (w->app == APP_VIEWER &&
					   gui_viewer_click(cursor_x, cursor_y)) {
					/* Viewer consumed the click. */
				} else if (w->app == APP_PACKAGES &&
					   gui_pkg_click(cursor_x, cursor_y)) {
					/* Package manager consumed the click. */
				} else if (w->app == APP_CALCULATOR &&
					   gui_calc_click(cursor_x, cursor_y)) {
					/* Calculator consumed the click. */
				} else if (cursor_y < w->y + TITLE_H) {
					dragging = 1;
					drag_win = w;
					drag_dx = cursor_x - w->x;
					drag_dy = cursor_y - w->y;
				}
			}
		}
	} else if (!(buttons & 1)) {
		if (dragging && drag_win) {
			int sw = (int)gfx_width();
			int sh = (int)gfx_height() - TASKBAR_H;

			if (cursor_y <= gui_scale_px(6)) {
				drag_win->x = 0;
				drag_win->y = 0;
				drag_win->w = sw;
				drag_win->h = sh;
			} else if (cursor_x <= gui_scale_px(4)) {
				drag_win->x = 0;
				drag_win->y = 0;
				drag_win->w = sw / 2;
				drag_win->h = sh;
			} else if (cursor_x >= sw - gui_scale_px(5)) {
				drag_win->x = sw / 2;
				drag_win->y = 0;
				drag_win->w = sw - sw / 2;
				drag_win->h = sh;
			}
		}
		dragging = 0;
		resizing = 0;
		drag_win = 0;
	}

	if (resizing && drag_win) {
		int maxw = (int)gfx_width() - drag_win->x;
		int maxh = (int)gfx_height() - TASKBAR_H - drag_win->y;
		int nw = cursor_x + resize_dx - drag_win->x;
		int nh = cursor_y + resize_dy - drag_win->y;

		if (nw < gui_scale_px(280))
			nw = gui_scale_px(280);
		if (nh < gui_scale_px(180))
			nh = gui_scale_px(180);
		if (nw > maxw)
			nw = maxw;
		if (nh > maxh)
			nh = maxh;
		drag_win->w = nw;
		drag_win->h = nh;
	} else if (dragging && drag_win) {
		int max_y = (int)gfx_height() - TASKBAR_H - TITLE_H;

		drag_win->x = cursor_x - drag_dx;
		drag_win->y = cursor_y - drag_dy;
		if (drag_win->y < 4)
			drag_win->y = 4;
		if (drag_win->y > max_y)
			drag_win->y = max_y;
		if (drag_win->x > (int)gfx_width() - 60)
			drag_win->x = (int)gfx_width() - 60;
		if (drag_win->x < -drag_win->w + 60)
			drag_win->x = -drag_win->w + 60;
	}

	{
		int hover = -1;
		int zone = 0;

		if (cursor_y >= (int)gfx_height() - TASKBAR_H) {
			hover = taskbar_app_at(cursor_x, cursor_y);
			zone = 2;
		} else {
			hover = desktop_icon_at(cursor_x, cursor_y);
			zone = 1;
		}
		gui_hover_set(hover, hover >= 0 ? zone : 0);
	}

	prev_buttons = buttons;
	if (old_buttons || buttons || ((dragging || resizing) && drag_win))
		full_redraw = 1;
	if (gui_hover_app != old_hover_app ||
	    gui_hover_zone != old_hover_zone)
		full_redraw = 1;
	if (cursor_y >= (int)gfx_height() - TASKBAR_H)
		full_redraw = 1;
	if (desktop_icon_at(cursor_x, cursor_y) >= 0)
		full_redraw = 1;
	{
		struct window *w = hit(cursor_x, cursor_y);

		if (w && cursor_y < w->y + TITLE_H)
			full_redraw = 1;
	}
	if (cursor_x == oldx && cursor_y == oldy && !full_redraw)
		return;
	if (full_redraw)
		gui_mark_dirty();
	else
		gui_mark_cursor_dirty();
}
