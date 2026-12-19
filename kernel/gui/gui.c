/* SPDX-License-Identifier: GPL-2.0 */

#include <asm/io.h>
#include <kernel/gfx.h>
#include <kernel/gui.h>
#include <kernel/printk.h>
#include <kernel/keyboard.h>
#include <kernel/shell.h>
#include <kernel/timer.h>
#include <kernel/types.h>
#include <kernel/uart.h>
#include <kernel/usb.h>

#include "gui.h"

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
		gui_lock_paint();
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

	shell_begin();
	last_second = (u32)(get_jiffies() / HZ);
	last_minute = last_second / 60;

	for (;;) {
		int c;

		shell_job_tick();

		while ((c = keyboard_getc()) >= 0) {
			if (gui_is_locked()) {
				gui_lock_input(c);
				continue;
			}
			/*
			 * The desktop starts clean.  Keys only reach the shell
			 * while the terminal window is open; they no longer
			 * pop the terminal up on every key press.
			 */
			if (!term_win.visible)
				continue;
			if (c == 3) {
				shell_interrupt_foreground();
				continue;
			}
			shell_feed_char((char)c);
			gui_mark_terminal_dirty();
		}

		while (uart_rx_ready()) {
			int uc = uart_getc();

			if (gui_is_locked())
				continue;
			if (uc == 3) {
				shell_interrupt_foreground();
				continue;
			}
			shell_feed_char((char)uc);
			/*
			 * The UART is the headless console.  Serial input does not
			 * dirty the desktop; only keyboard input repaints it.
			 */
		}

		/*
		 * xHCI input is interrupted driven now (MSI vector 0x40), so
		 * the main loop no longer polls the event ring.
		 */

		{
			u32 sec = (u32)(get_jiffies() / HZ);

			if (sec != last_second) {
				last_second = sec;
				if (clk_win.visible || sec / 60 != last_minute)
					gui_mark_widget_dirty();
				last_minute = sec / 60;
			}
		}

		gui_anim_tick();
		if (gui_anim_active())
			gui_mark_dirty();

		/*
		 * Input is sampled every tick, but painting is capped to 125 fps.
		 * Unchanged regions stay in the scene cache, so typing, the
		 * minute clock and mouse motion only repaint small dirty areas.
		 */
		if (dirty) {
			u64 now = get_jiffies();

			if (now - last_draw >= 8) {
				u32 pending = dirty;

				dirty = 0;
				if (pending & DIRTY_FULL) {
					gui_redraw();
					if (gui_is_locked())
						gui_lock_paint();
				} else {
					u32 saved = dirty;

					dirty = pending;
					gui_paint_dirty();
					dirty = saved;
				}
				last_draw = now;
			}
		}

		hlt();
	}
}