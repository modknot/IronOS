/* SPDX-License-Identifier: GPL-2.0 */
#include <ironos/io/errno.h>
#include <ironos/io/gfx.h>
#include <ironos/io/gui.h>
#include <ironos/io/print.h>
#include <ironos/io/time.h>
#include <ironos/io/shell.h>
#include <ironos/io/string.h>
#include <ironos/io/types.h>

#include "gui.h"

#define LOCK_PASSWORD_MAX 63

static int locked;
static char password[LOCK_PASSWORD_MAX + 1];
static u32 password_len;
static int failed;

int gui_is_locked(void)
{
	return locked;
}

int gui_lock_screen(void)
{
	if (!shell_current_login()[0])
		return -EINVAL;
	locked = 1;
	password_len = 0;
	password[0] = '\0';
	failed = 0;
	gui_mark_dirty();
	return 0;
}

/*
 * Consume one key while the desktop is locked.  Returns 1 when the key was
 * consumed so the caller must not feed it to the shell.
 */
int gui_lock_input(int c)
{
	if (!locked)
		return 0;

	if (c == '\r' || c == '\n') {
		password[password_len] = '\0';
		if (password_len && shell_verify_password(password) == 0) {
			locked = 0;
			password_len = 0;
			password[0] = '\0';
			failed = 0;
		} else {
			failed = 1;
			password_len = 0;
			password[0] = '\0';
		}
		gui_mark_dirty();
		return 1;
	}
	if (c == '\b' || c == 127) {
		if (password_len) {
			password_len--;
			password[password_len] = '\0';
			gui_mark_dirty();
		}
		return 1;
	}
	if (c >= 32 && c < 127 && password_len < LOCK_PASSWORD_MAX) {
		password[password_len++] = (char)c;
		password[password_len] = '\0';
		failed = 0;
		gui_mark_dirty();
	}
	return 1;
}

void gui_lock_paint(void)
{
	int sw = (int)gfx_width();
	int sh = (int)gfx_height();
	int cw;
	int ch;
	int x;
	int y;
	int i;
	char clock[8];
	char line[96];
	struct io_rtc t;
	u32 bg = 0x10161f;
	u32 card = 0x1a2432;
	u32 border = 0x33465f;

	gfx_fill(0, 0, sw, sh, bg);

	cw = gui_scale_px(420);
	if (cw > sw - gui_scale_px(32))
		cw = sw - gui_scale_px(32);
	ch = gui_scale_px(280);
	x = (sw - cw) / 2;
	y = (sh - ch) / 2;

	gfx_fill(x, y, cw, ch, card);
	gfx_rect(x, y, cw, ch, border);

	if (io_rtc_read(&t) == 0)
		snprintf(clock, sizeof(clock), "%02u:%02u",
			 (unsigned int)t.hour, (unsigned int)t.min);
	else
		snprintf(clock, sizeof(clock), "--:--");

	gfx_text_size(x + (cw - gfx_text_width_size(clock, FONT_PX_CLOCK)) / 2,
		      y + gui_scale_px(28), clock, 0xffffff, card, FONT_PX_CLOCK);
	gfx_text_size(x + (cw - gfx_text_width_size(
			      gui_l("IronOS locked", "IronOS 已锁定"),
			      FONT_PX_SUBTITLE)) / 2,
		      y + gui_scale_px(120),
		      gui_l("IronOS locked", "IronOS 已锁定"),
		      0xffffff, card, FONT_PX_SUBTITLE);

	snprintf(line, sizeof(line), gui_l("Sign in as %s",
					   "登录身份：%s"),
		 shell_current_login());
	gfx_text(x + (cw - gfx_text_width(line)) / 2,
		 y + gui_scale_px(160), line, 0xb8c7da, card);

	{
		int box_w = cw - gui_scale_px(80);
		int box_h = gui_scale_px(38);
		int bx = x + gui_scale_px(40);
		int by = y + gui_scale_px(188);
		int count = (int)password_len;
		int dot_w = gui_scale_px(10);
		int start;

		gfx_fill(bx, by, box_w, box_h, 0x0d131c);
		gfx_rect(bx, by, box_w, box_h, failed ? 0xc24a4a : border);
		start = bx + gui_scale_px(14);
		for (i = 0; i < count && i < 32; i++)
			gfx_fill(start + i * dot_w, by + box_h / 2 - 2,
				 gui_scale_px(5), gui_scale_px(5), 0xffffff);
	}

	if (failed)
		gfx_text(x + (cw - gfx_text_width(
				      gui_l("Wrong password, try again",
					    "密码错误，请重试"))) / 2,
			 y + gui_scale_px(238),
			 gui_l("Wrong password, try again", "密码错误，请重试"),
			 0xe07a7a, card);
	else
		gfx_text(x + (cw - gfx_text_width(
				      gui_l("Type password and press Enter",
					    "输入密码后按回车"))) / 2,
			 y + gui_scale_px(238),
			 gui_l("Type password and press Enter",
			       "输入密码后按回车"),
			 0x8ea3bd, card);
}