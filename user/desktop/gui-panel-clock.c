/* SPDX-License-Identifier: GPL-2.0 */

#include <ironos/io/gfx.h>
#include <ironos/io/gui.h>
#include <ironos/io/print.h>
#include <ironos/io/time.h>
#include <ironos/io/string.h>
#include <ironos/io/time.h>
#include <ironos/io/types.h>

#include "gui.h"

void paint_clock(const struct window *w)
{
	struct io_rtc t;
	char big[8];
	char small[32];
	int text_w;
	int cx;
	int y = w->y + TITLE_H + gui_scale_px(18);

	gfx_fill(w->x + 1, w->y + TITLE_H, w->w - 2,
		 w->h - TITLE_H - 1, COL_BODY);

	if (io_rtc_read(&t) == 0) {
		if (gui_clock_is_24h()) {
			snprintf(big, sizeof(big), "%02u:%02u", t.hour, t.min);
			if (gui_language_zh())
				snprintf(small, sizeof(small),
					 "%04u年%u月%u日    %02u 秒",
					 (unsigned int)t.year, t.month, t.day,
					 t.sec);
			else
				snprintf(small, sizeof(small),
					 "%04u-%02u-%02u    %02u sec",
					 (unsigned int)t.year, t.month, t.day,
					 t.sec);
		} else {
			u32 hr = t.hour % 12;

			if (hr == 0)
				hr = 12;
			snprintf(big, sizeof(big), "%02u:%02u",
				 (unsigned int)hr, t.min);
			if (gui_language_zh())
				snprintf(small, sizeof(small),
					 "%04u年%u月%u日    %s",
					 (unsigned int)t.year, t.month, t.day,
					 t.hour < 12 ? "上午" : "下午");
			else
				snprintf(small, sizeof(small),
					 "%04u-%02u-%02u    %s",
					 (unsigned int)t.year, t.month, t.day,
					 t.hour < 12 ? "AM" : "PM");
		}
	} else {
		u32 up = (u32)io_uptime_seconds();

		snprintf(big, sizeof(big), "%02u:%02u", up / 60, up % 60);
		snprintf(small, sizeof(small), "%s",
			 gui_l("uptime clock", "运行时钟"));
	}

	text_w = gfx_text_width_size(big, FONT_PX_CLOCK);
	cx = w->x + (w->w - text_w) / 2;
	gfx_text_size(cx, y, big, COL_TEXT, COL_BODY, FONT_PX_CLOCK);

	{
		int sw = gfx_text_width(small);

		gfx_text(w->x + (w->w - sw) / 2,
			 y + font_line_height(FONT_PX_CLOCK) +
				 gui_scale_px(10),
			 small, COL_MUTED, COL_BODY);
	}
}
