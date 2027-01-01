// SPDX-License-Identifier: GPL-2.0

#include <ironos/io/gfx.h>
#include <ironos/io/locale.h>
#include <ironos/io/print.h>
#include <ironos/io/string.h>
#include <ironos/io/time.h>
#include <ironos/io/persist.h>
#include <ironos/io/locale-data.h>
#include <ironos/io/types.h>

#include "gui.h"
#include "gui-settings.h"

void paint_clock(const struct window *w)
{
	struct io_rtc t;
	struct iron_settings *s = gui_cfg();
	char big[32];
	char date[64];
	char sec[32];
	char extra[64];
	char zone[96];
	int y = w->y + TITLE_H + gui_scale_px(24);
	int cx = w->x + w->w / 2;
	int zh = gui_language_zh();

	gfx_fill(w->x + 1, w->y + TITLE_H, w->w - 2,
		 w->h - TITLE_H - 1, COL_BODY);
	big[0] = date[0] = sec[0] = extra[0] = zone[0] = '\0';

	if (io_locale_local_rtc(&t) == 0) {
		io_locale_format_short_time(&t, big, sizeof(big));
		io_locale_format_long_date(&t, date, sizeof(date));
		io_locale_format_long_time(&t, sec, sizeof(sec));
		if (s->extra_calendar == IO_EXTRA_CAL_LUNAR)
			io_locale_format_lunar(&t, extra, sizeof(extra));
		else if (s->extra_calendar == IO_EXTRA_CAL_UTC) {
			struct io_rtc utc;

			if (io_rtc_read(&utc) == 0)
				io_locale_format_utc(&utc, extra, sizeof(extra));
		}
		zone[0] = '\0';
		{
			const struct io_timezone *tz =
				io_locale_timezone_at(s->timezone_index);
			if (tz)
				snprintf(zone, sizeof(zone), "%s  (UTC%c%02d:%02d)",
					 zh ? tz->name_zh : tz->name_en,
					 tz->std_offset < 0 ? '-' : '+',
					 (tz->std_offset < 0 ? -tz->std_offset :
					  tz->std_offset) / 60,
					 (tz->std_offset < 0 ? -tz->std_offset :
					  tz->std_offset) % 60);
		}
	} else {
		u32 up = (u32)io_uptime_seconds();

		snprintf(big, sizeof(big), "%02u:%02u", up / 60, up % 60);
		snprintf(date, sizeof(date), "%s",
			 gui_l("uptime clock", "运行时钟"));
	}

	{
		int tw = gfx_text_width_size(big, FONT_PX_CLOCK);

		gfx_text_size(cx - tw / 2, y, big, COL_TEXT, COL_BODY,
			      FONT_PX_CLOCK);
		y += font_line_height(FONT_PX_CLOCK) + gui_scale_px(12);
	}
	if (date[0]) {
		int tw = gfx_text_width_size(date, FONT_PX_SUBTITLE);

		gfx_text_size(cx - tw / 2, y, date, COL_TEXT, COL_BODY,
			      FONT_PX_SUBTITLE);
		y += font_line_height(FONT_PX_SUBTITLE) + gui_scale_px(6);
	}
	if (sec[0]) {
		char line[64];

		snprintf(line, sizeof(line), "%s  %s", sec,
			 t.hour < 12 ? (gui_l("AM", "上午")) :
			 (gui_l("PM", "下午")));
		int tw = gfx_text_width_size(line, FONT_PX_BODY);

		gfx_text_size(cx - tw / 2, y, line, COL_MUTED, COL_BODY,
			      FONT_PX_BODY);
		y += font_line_height(FONT_PX_BODY) + gui_scale_px(6);
	}
	if (extra[0]) {
		int tw = gfx_text_width_size(extra, FONT_PX_BODY);

		gfx_text_size(cx - tw / 2, y, extra, COL_ACCENT,
			      COL_BODY, FONT_PX_BODY);
		y += font_line_height(FONT_PX_BODY) + gui_scale_px(4);
	}
	if (zone[0]) {
		int tw = gfx_text_width_size(zone, FONT_PX_CAPTION);

		gfx_text_size(cx - tw / 2, y, zone, COL_MUTED, COL_BODY,
			      FONT_PX_CAPTION);
	}
	(void)w;
}
