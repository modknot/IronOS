/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Notification center: bounded in-memory list with a tray bell, a toast for
 * the latest event and a drop-down history panel.
 */
#include <ironos/io/display.h>
#include <ironos/io/gfx.h>
#include <ironos/io/gui.h>
#include <ironos/io/time.h>
#include <ironos/io/print.h>
#include <ironos/io/string.h>
#include <ironos/io/system.h>
#include <ironos/io/types.h>

#include "gui.h"

#define NOTIFY_MAX 16
#define NOTIFY_W 330

struct notify_item {
	char title[40];
	char body[96];
	u64 stamp;
};

static struct notify_item items[NOTIFY_MAX];
static int count;
static int unread;
static int panel_open;
static u64 toast_until;

static int panel_rect(int *x, int *y, int *w, int *h)
{
	int sw = (int)gfx_width();
	int sh = (int)gfx_height();

	*w = gui_scale_px(NOTIFY_W);
	*h = gui_scale_px(96 + (count > 5 ? 5 : count) * 46);
	*x = sw - *w - gui_scale_px(10);
	*y = sh - TASKBAR_H - *h - gui_scale_px(10);
	if (*y < gui_scale_px(8))
		*y = gui_scale_px(8);
	return 0;
}

void gui_notify(const char *title, const char *body)
{
	struct notify_item *it;

	if (!title)
		title = "IronOS";
	if (!body)
		body = "";
	if (count >= NOTIFY_MAX) {
		memmove(&items[0], &items[1],
			(NOTIFY_MAX - 1) * sizeof(items[0]));
		count = NOTIFY_MAX - 1;
	}
	it = &items[count++];
	memset(it, 0, sizeof(*it));
	strncpy(it->title, title, sizeof(it->title) - 1);
	strncpy(it->body, body, sizeof(it->body) - 1);
	it->stamp = io_uptime_ms();
	unread++;
	toast_until = it->stamp + 4000;
	gui_mark_dirty();
}

void gui_notify_toggle(void)
{
	panel_open = !panel_open;
	if (panel_open)
		unread = 0;
	gui_mark_dirty();
}

int gui_notify_visible(void)
{
	return panel_open;
}

int gui_notify_bell_at(int x, int y)
{
	int w = (int)gfx_width();
	int h = (int)gfx_height();
	int bx = w - gui_scale_px(150);
	int by = h - TASKBAR_H + gui_scale_px(8);
	int bw = gui_scale_px(36);

	return x >= bx - gui_scale_px(4) && x < bx + bw &&
	       y >= by - gui_scale_px(4) && y < by + gui_scale_px(36);
}

int gui_notify_click(int x, int y)
{
	int px, py, pw, ph;

	if (!panel_open)
		return 0;
	panel_rect(&px, &py, &pw, &ph);
	if (x < px || x >= px + pw || y < py || y >= py + ph) {
		panel_open = 0;
		gui_mark_dirty();
		return 0;
	}
	if (y >= py + ph - gui_scale_px(38)) {
		gui_notify_clear();
		return 1;
	}
	return 1;
}

void gui_notify_clear(void)
{
	count = 0;
	unread = 0;
	panel_open = 0;
	gui_mark_dirty();
}

void draw_notify_bell(int taskbar_y, int width)
{
	int sw = (int)gfx_width();
	int bx = sw - gui_scale_px(150);
	int by = taskbar_y + gui_scale_px(12);
	int cx = bx + gui_scale_px(18);
	int cy = by + gui_scale_px(8);
	u32 c = gui_theme_muted();
	int r = gui_scale_px(6);

	/* Rounded Fluent bell silhouette: dome, skirt and clapper. */
	gui_fill_circle(cx, cy, r, c);
	gfx_fill(cx - r, cy, r * 2, gui_scale_px(12), c);
	gfx_fill(cx - r - gui_scale_px(1), cy + gui_scale_px(11),
		 r * 2 + gui_scale_px(2), 1, c);
	gui_fill_round_rect(cx - r - gui_scale_px(2),
			    cy + gui_scale_px(10),
			    r * 2 + gui_scale_px(4),
			    gui_scale_px(3), gui_scale_px(1), c);
	gui_fill_circle(cx, cy + gui_scale_px(16), gui_scale_px(2), c);
	if (unread > 0) {
		char badge[8];

		gui_fill_circle(bx + gui_scale_px(27), by - gui_scale_px(1),
				gui_scale_px(7), 0xe5484d);
		snprintf(badge, sizeof(badge), "%d",
			 unread > 9 ? 9 : unread);
		gfx_text_size_transparent(bx + gui_scale_px(24), by - gui_scale_px(8),
					  badge, 0xffffff, FONT_PX_CAPTION);
	}
	(void)width;
}

void draw_notifications(void)
{
	int px, py, pw, ph;
	int sw = (int)gfx_width();
	u64 now = io_uptime_ms();
	int i;

	if (panel_open) {
		panel_rect(&px, &py, &pw, &ph);
		gui_draw_shadow(px, py, pw, ph, WIN_RADIUS, gui_scale_px(14), 110);
		gui_fill_round_rect(px, py, pw, ph, WIN_RADIUS, COL_BORDER);
		gui_fill_round_rect(px + 1, py + 1, pw - 2, ph - 2,
				    WIN_RADIUS - 1, COL_PANEL);
		gfx_text_bold_size_transparent(px + gui_scale_px(14),
					       py + gui_scale_px(12),
					       gui_l("Notifications", "通知中心"),
					       COL_TEXT, FONT_PX_BODY);
		gfx_hline(px + gui_scale_px(12), py + gui_scale_px(40),
			  pw - gui_scale_px(24), COL_PANEL_LINE);
		if (!count) {
			gfx_text_size_transparent(px + gui_scale_px(14),
						  py + gui_scale_px(56),
						  gui_l("No notifications",
							"暂无通知"),
						  COL_MUTED, FONT_PX_BODY);
		}
		for (i = 0; i < count && i < 5; i++) {
			int start = count > 5 ? count - 5 : 0;
			int idx = start + i;
			int iy = py + gui_scale_px(48 + i * 46);

			gui_fill_round_rect(px + gui_scale_px(10), iy,
					    pw - gui_scale_px(20),
					    gui_scale_px(40), RADIUS_SM,
					    gui_theme_card());
			gfx_text_size_transparent(px + gui_scale_px(18),
						  iy + gui_scale_px(4),
						  items[idx].title, COL_TEXT,
						  FONT_PX_CAPTION);
			gfx_text_size_transparent(px + gui_scale_px(18),
						  iy + gui_scale_px(20),
						  items[idx].body, COL_MUTED,
						  FONT_PX_CAPTION);
		}
		gfx_text_size_transparent(px + gui_scale_px(14),
					  py + ph - gui_scale_px(28),
					  gui_l("Clear all", "清空全部"),
					  COL_ACCENT, FONT_PX_CAPTION);
		return;
	}
	if (count > 0 && now < toast_until) {
		struct notify_item *it = &items[count - 1];
		int tw = gui_scale_px(NOTIFY_W);
		int tx = sw - tw - gui_scale_px(10);
		int ty = (int)gfx_height() - TASKBAR_H - gui_scale_px(78);

		gui_draw_shadow(tx, ty, tw, gui_scale_px(62), WIN_RADIUS,
				gui_scale_px(10), 90);
		gui_fill_round_rect(tx, ty, tw, gui_scale_px(62), WIN_RADIUS,
				    COL_PANEL);
		gui_round_rect_outline(tx, ty, tw, gui_scale_px(62), WIN_RADIUS,
				       COL_BORDER, 1);
		gfx_text_size_transparent(tx + gui_scale_px(12), ty + gui_scale_px(8),
					  it->title, COL_TEXT, FONT_PX_CAPTION);
		gfx_text_size_transparent(tx + gui_scale_px(12), ty + gui_scale_px(28),
					  it->body, COL_MUTED, FONT_PX_CAPTION);
	}
}
