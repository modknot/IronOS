/* SPDX-License-Identifier: GPL-2.0 */

#include <ironos/io/console.h>
#include <ironos/io/gfx.h>
#include <ironos/io/string.h>
#include <ironos/io/types.h>

#include "gui.h"

void paint_terminal(const struct window *w)
{
	int cx = w->x + 1;
	int cy = w->y + TITLE_H;
	int cw = w->w - 2;
	int ch = w->h - TITLE_H - 1;
	int row_h = font_line_height(FONT_PX_BODY);
	int pad_x = gui_scale_px(8);
	int pad_y = gui_scale_px(6);
	int rows = (ch - pad_y) / row_h;
	int total = io_console_vt_count();
	int start;
	int i;

	gfx_fill(cx, cy, cw, ch, COL_BODY);

	start = total > rows ? total - rows : 0;

	for (i = start; i < total; i++) {
		const char *s = io_console_vt_line(i);
		u32 color = COL_TEXT;

		if (s[0] == 'i' && s[1] == 'r' && s[2] == 'o' &&
		    s[3] == 'n' && s[4] == 'o' && s[5] == 's')
			color = COL_PROMPT;

		gfx_text_mono(cx + pad_x, cy + pad_y + (i - start) * row_h,
			      s, color, COL_BODY);
	}

	if (total > 0) {
		const char *last = io_console_vt_line(total - 1);

		if (last[0]) {
			int px = cx + pad_x + gfx_text_width_mono(last);
			int py = cy + pad_y + (total - 1 - start) * row_h;
			int cw_cursor = gfx_text_width_mono("M");

			gfx_fill(px, py, cw_cursor > 0 ? cw_cursor : pad_x,
				 row_h, COL_PROMPT);
		}
	}
}
