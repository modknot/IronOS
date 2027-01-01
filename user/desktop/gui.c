/* SPDX-License-Identifier: GPL-2.0 */

#include <ironos/io/io.h>
#include <ironos/io/console.h>
#include <ironos/io/display.h>
#include <ironos/io/gfx.h>
#include <ironos/io/gui.h>
#include <ironos/io/display.h>
#include <ironos/io/persist.h>
#include <ironos/io/print.h>
#include <ironos/io/string.h>
#include <ironos/io/time.h>
#include <ironos/io/types.h>
#include <ironos/io/usb.h>

#include "gui.h"
#include "gui-settings.h"

int gui_keyboard_filter(char c);

enum {
	DIRTY_FULL = 1,
	DIRTY_TERMINAL = 2,
	DIRTY_CLOCK = 4,
	DIRTY_CURSOR = 8,
};

static volatile u32 dirty;
static u32 last_second = 0xffffffff;
static u32 last_minute = 0xffffffff;

/* Round a 100% metric to the active Fluent DPI tier. */
int gui_scale_px(int value)
{
	int scale = gfx_ui_scale();

	if (value <= 0)
		return 0;
	return (value * scale + 50) / 100;
}

void gui_mark_dirty(void)
{
	dirty |= DIRTY_FULL;
}

void gui_mark_terminal_dirty(void)
{
	if (term_win.visible && !(dirty & DIRTY_FULL))
		dirty |= DIRTY_TERMINAL;
}

void gui_mark_widget_dirty(void)
{
	if (!(dirty & DIRTY_FULL))
		dirty |= DIRTY_CLOCK;
}

void gui_mark_cursor_dirty(void)
{
	if (!(dirty & DIRTY_FULL))
		dirty |= DIRTY_CURSOR;
}

void gui_init(void)
{
	/* Implemented by the window manager half of the desktop. */
	gui_wm_init();
}

int gui_mouse_ready(void)
{
	return xhci_mouse_ready();
}

static void gui_paint_dirty(void)
{
	int sw = (int)gfx_width();
	int sh = (int)gfx_height();

	if (gui_is_locked()) {
		gui_lock_redraw_cursor();
		return;
	}
	if (dirty & DIRTY_FULL) {
		gui_redraw();
		return;
	}
	if ((dirty & DIRTY_TERMINAL) && term_win.visible) {
		int m = gui_scale_px(24);

		gui_redraw_region(term_win.x - m, term_win.y - m,
				  term_win.w + m * 2, term_win.h + m * 2);
	}
	if (dirty & DIRTY_CLOCK) {
		int cw = gui_scale_px(150);
		int m = gui_scale_px(24);

		gui_redraw_region(sw - cw, sh - TASKBAR_H, cw, TASKBAR_H);
		if (clk_win.visible)
			gui_redraw_region(clk_win.x - m, clk_win.y - m,
					  clk_win.w + m * 2, clk_win.h + m * 2);
	}
	if (dirty & DIRTY_CURSOR)
		gui_redraw_cursor();
}

void gui_run(void)
{
	u64 last_draw = 0;
	u32 last_console_gen;

	(void)io_desktop_cmd(IO_DESKTOP_CMD_ACTIVE, (const void *)1,
				 NULL, 0);
	if (io_sysctl(100, NULL, NULL, 0) > 0)
		gui_launch_app(0);
	last_second = (u32)(io_jiffies() / IO_HZ);
	last_minute = last_second / 60;
	last_console_gen = io_console_generation();

	for (;;) {
		struct io_input_event events[64];
		long n;
		long i;
		int waited = 0;

		if (io_desktop_cmd(IO_DESKTOP_CMD_LOCK, NULL, NULL, 0) > 0) {
			gui_lock_screen();
			gui_mark_dirty();
		}
		if (!dirty && !gui_anim_active()) {
			u32 wait_ms = 1000 - (u32)(io_jiffies() % IO_HZ);

			if (!wait_ms)
				wait_ms = 1;
			n = io_input_wait(events, 64, wait_ms);
			waited = 1;
		} else {
			n = io_input_poll(events, 64);
		}
		for (i = 0; i < n; i++) {
			if (events[i].type == 0) {
				gui_mouse_event((s8)events[i].a, (s8)events[i].b,
						(u32)events[i].c);
				continue;
			}
			if (events[i].type == 2) {
				gui_mouse_abs(events[i].a, events[i].b,
					      (u32)events[i].c);
				continue;
			}
			int c = events[i].a;

			if (gui_is_locked()) {
				gui_lock_input(c);
				continue;
			}
			if (c == 0) {
				gui_ime_toggle();
				continue;
			}
			if (top_win == &set_win && set_win.visible) {
				if (!gui_settings_key((char)c))
					top_win = &set_win;
				gui_mark_dirty();
				continue;
			}
			if (gui_ime_key((char)c)) {
				gui_mark_dirty();
				continue;
			}
			if (gui_keyboard_filter((char)c)) {
				gui_mark_dirty();
				continue;
			}
			if (!term_win.visible)
				continue;
			io_tty_feed(c);
			gui_mark_terminal_dirty();
		}

		{
			u32 gen = io_console_generation();

			if (gen != last_console_gen) {
				last_console_gen = gen;
				gui_mark_terminal_dirty();
			}
		}
		{
			u32 sec = (u32)(io_jiffies() / IO_HZ);

			if (sec != last_second) {
				last_second = sec;
				if (clk_win.visible || sec / 60 != last_minute)
					gui_mark_widget_dirty();
				last_minute = sec / 60;
			}
		}

		if (set_win.visible)
			settings_tick();
		gui_anim_tick();
		if (gui_anim_active())
			gui_mark_dirty();

		if (dirty) {
			u64 now = io_jiffies();

			if (now - last_draw >= 8) {
				u32 pending = dirty;

				dirty = 0;
				if (pending & DIRTY_FULL) {
					if (gui_is_locked())
						gui_lock_paint();
					else
						gui_redraw();
				} else {
					u32 saved = dirty;

					dirty = pending;
					gui_paint_dirty();
					dirty = saved;
				}
				last_draw = now;
			}
		}

		if (!waited && n <= 0)
			io_sleep(8);
	}
}

int ironos_main(int argc, char **argv)
{
	struct io_display disp;

	(void)argc;
	(void)argv;
	if (io_display_info(&disp) < 0)
		return 1;
	if (gfx_init(0, disp.width, disp.height, disp.stride, disp.format) < 0) {
		io_print("desktop: display map failed\n");
		return 1;
	}
	{
		void *map = io_display_map();

		if (disp.monitors > 1 && disp.width2 && disp.height2 &&
		    (u64)disp.offset2 < 0xffffffffULL) {
			gfx_init_second((u8 *)map + disp.offset2,
					disp.width2, disp.height2,
					disp.stride2, disp.format2, 1);
		}
	}
	gui_init();
	if (gui_settings_load() != 0 && gui_login_needs_setup())
		gui_detect_initial_locale();
	settings_reset_state();
	persist_log_init();
	persist_log_write("desktop initialised");
	gui_run();
	return 0;
}
