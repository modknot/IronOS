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

static volatile int dirty;
static u32 last_second = 0xffffffff;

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
	dirty = 1;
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

void gui_run(void)
{
	u64 last_draw = 0;
	u64 next_beat = 2000;

	shell_begin();
	last_second = (u32)(get_jiffies() / HZ);

	for (;;) {
		int c;

		if (get_jiffies() >= next_beat) {
			next_beat = get_jiffies() + 2000;
			printk("dbg: gui alive\n");
		}

		while ((c = keyboard_getc()) >= 0) {
			/*
			 * The desktop starts clean.  Keys only reach the shell
			 * while the terminal window is open; they no longer
			 * pop the terminal up on every key press.
			 */
			if (!term_win.visible)
				continue;
			shell_feed_char((char)c);
			dirty = 1;
		}

		while (uart_rx_ready()) {
			int uc = uart_getc();

			shell_feed_char((char)uc);
			/*
			 * The UART is the headless console.  Serial input does not
			 * dirty the desktop; only keyboard input repaints it.
			 */
		}

		/*
		 * xHCI input is interrupt driven now (MSI vector 0x40), so
		 * the main loop no longer polls the event ring.
		 */

		{
			u32 sec = (u32)(get_jiffies() / HZ);

			if (sec != last_second) {
				last_second = sec;
				dirty = 1;
			}
		}

		gui_anim_tick();
		if (gui_anim_active())
			dirty = 1;

		/*
		 * Input is sampled every tick, but a full 1280x800 repaint is
		 * far more expensive than a poll, so cap the paint rate to
		 * 125 fps.  dirty stays set until the frame is actually drawn.
		 */
		if (dirty) {
			u64 now = get_jiffies();

			if (now - last_draw >= 8) {
				gui_redraw();
				dirty = 0;
				last_draw = now;
			}
		}

		hlt();
	}
}
