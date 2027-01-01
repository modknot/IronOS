/* SPDX-License-Identifier: GPL-2.0 */
#include <ironos/io/auth.h>
#include <ironos/io/errno.h>
#include <ironos/io/gfx.h>
#include <ironos/io/gui.h>
#include <ironos/io/print.h>
#include <ironos/io/time.h>
#include <ironos/io/shell.h>
#include <ironos/io/string.h>
#include <ironos/io/types.h>

#include "gui.h"

enum gate_mode {
	GATE_NONE = 0,
	GATE_LOGIN,
	GATE_SETUP_1,
	GATE_SETUP_2,
	GATE_UNAVAILABLE,
	GATE_LOCKED,
};

static int locked;
static int mode;
static char username[IO_AUTH_NAME_MAX + 1];
static u32 username_len;
static char password[IO_AUTH_PASSWORD_MAX + 1];
static u32 password_len;
static char confirm[IO_AUTH_PASSWORD_MAX + 1];
static u32 confirm_len;
static int focus;
static int failed;
static int notice_ok;
static u32 attempts;
static u32 lock_until;
static int auth_error;
static char session_user[IO_AUTH_NAME_MAX + 1];
static char notice[128];

static void clear_buf(char *buf, u32 *len)
{
	u32 i;

	for (i = 0; i <= *len && i <= IO_AUTH_PASSWORD_MAX; i++)
		buf[i] = '\0';
	*len = 0;
}

static void clear_secrets(void)
{
	clear_buf(password, &password_len);
	clear_buf(confirm, &confirm_len);
}

static void set_notice(const char *text, int ok)
{
	if (!text) {
		notice[0] = '\0';
		notice_ok = 0;
		return;
	}
	strncpy(notice, text, sizeof(notice) - 1);
	notice[sizeof(notice) - 1] = '\0';
	notice_ok = ok;
}

int gui_is_locked(void)
{
	return locked;
}

void gui_login_init(void)
{
	int status;

	locked = 1;
	mode = GATE_LOGIN;
	username[0] = '\0';
	username_len = 0;
	clear_secrets();
	focus = 1;
	failed = 0;
	notice_ok = 0;
	notice[0] = '\0';
	attempts = 0;
	lock_until = 0;
	auth_error = 0;
	session_user[0] = '\0';

	status = io_auth_database_load();
	if (status == 0) {
		strcpy(username, "root");
		username_len = 4;
		focus = 1;
	} else if (status == -ENOENT) {
		mode = GATE_SETUP_1;
		focus = 0;
	} else {
		mode = GATE_UNAVAILABLE;
		auth_error = status;
	}
}

int gui_lock_screen(void)
{
	const char *who = session_user[0] ? session_user : shell_current_login();

	if (!who || !who[0])
		return -EINVAL;
	if (strcmp(username, who)) {
		strncpy(username, who, IO_AUTH_NAME_MAX);
		username[IO_AUTH_NAME_MAX] = '\0';
		username_len = (u32)strlen(username);
	}
	locked = 1;
	mode = GATE_LOCKED;
	focus = 1;
	failed = 0;
	notice_ok = 0;
	notice[0] = '\0';
	clear_secrets();
	gui_mark_dirty();
	return 0;
}

static int username_char(int c)
{
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
	       (c >= '0' && c <= '9') || c == '_' || c == '-';
}

static void submit_login(void)
{
	struct io_cred cred;
	unsigned int now = io_uptime_seconds();
	int ret;

	if ((int)(lock_until - now) > 0) {
		failed = 1;
		set_notice(gui_l("Too many attempts. Wait 30 seconds.",
				 "失败次数过多，请 30 秒后再试"), 0);
		gui_mark_dirty();
		return;
	}
	if (!username_len) {
		failed = 1;
		set_notice(gui_l("Enter a user name", "请输入用户名"), 0);
		focus = 0;
		gui_mark_dirty();
		return;
	}
	password[password_len] = '\0';
	ret = io_auth_login(username, password, &cred);
	if (ret < 0) {
		if (ret == -ENODEV || ret == -ENOENT) {
			mode = GATE_UNAVAILABLE;
			auth_error = ret;
			failed = 0;
			set_notice(NULL, 0);
			gui_mark_dirty();
			return;
		}
		attempts++;
		failed = 1;
		if (attempts >= 5) {
			attempts = 0;
			lock_until = now + 30;
			set_notice(gui_l("Too many attempts. Wait 30 seconds.",
					 "失败次数过多，请 30 秒后再试"), 0);
		} else {
			set_notice(gui_l("Wrong user name or password",
					 "用户名或密码错误，请重试"), 0);
		}
		clear_buf(password, &password_len);
		gui_mark_dirty();
		return;
	}
	attempts = 0;
	lock_until = 0;
	locked = 0;
	mode = GATE_NONE;
	failed = 0;
	strncpy(session_user, username, IO_AUTH_NAME_MAX);
	session_user[IO_AUTH_NAME_MAX] = '\0';
	set_notice(NULL, 0);
	clear_secrets();
	gui_mark_dirty();
}

static void submit_setup_1(void)
{
	password[password_len] = '\0';
	if (password_len < 8 || password_len > IO_AUTH_PASSWORD_MAX) {
		failed = 1;
		set_notice(gui_l("Password must be 8 to 63 characters",
				 "密码长度需为 8 到 63 个字符"), 0);
		gui_mark_dirty();
		return;
	}
	clear_buf(confirm, &confirm_len);
	mode = GATE_SETUP_2;
	failed = 0;
	set_notice(NULL, 0);
	gui_mark_dirty();
}

static void submit_setup_2(void)
{
	int ret;

	confirm[confirm_len] = '\0';
	if (confirm_len != password_len ||
	    memcmp(confirm, password, password_len) != 0) {
		clear_secrets();
		mode = GATE_SETUP_1;
		focus = 0;
		failed = 1;
		set_notice(gui_l("Passwords do not match. Try again",
				 "两次输入的密码不一致，请重新设置"), 0);
		gui_mark_dirty();
		return;
	}
	ret = io_auth_root_setup(password);
	if (ret < 0) {
		if (ret == -EEXIST) {
			clear_secrets();
			mode = GATE_LOGIN;
			strcpy(username, "root");
			username_len = 4;
			focus = 1;
			failed = 0;
			set_notice(gui_l("Account already exists. Sign in.",
					 "账户已存在，请登录"), 1);
		} else {
			failed = 1;
			set_notice(gui_l("Cannot save password on /iron (error)",
					 "无法保存密码到 /iron 数据卷"), 0);
		}
		gui_mark_dirty();
		return;
	}
	clear_secrets();
	mode = GATE_LOGIN;
	strcpy(username, "root");
	username_len = 4;
	focus = 1;
	attempts = 0;
	lock_until = 0;
	failed = 0;
	set_notice(gui_l("Root password saved. Sign in.",
			 "root 密码已设置，请输入密码登录"), 1);
	gui_mark_dirty();
}

static void submit_lock(void)
{
	struct io_cred cred;

	password[password_len] = '\0';
	if (password_len && io_auth_login(username, password, &cred) == 0) {
		locked = 0;
		mode = GATE_NONE;
		failed = 0;
		set_notice(NULL, 0);
		clear_secrets();
	} else {
		failed = 1;
		set_notice(gui_l("Wrong password, try again",
				 "密码错误，请重试"), 0);
		clear_buf(password, &password_len);
	}
	gui_mark_dirty();
}

/*
 * Consume one key while the desktop is gated.  Returns 1 when the key was
 * consumed so the caller must not feed it to the shell.
 */
int gui_lock_input(int c)
{
	char *buf;
	u32 *len;

	if (!locked)
		return 0;

	if (mode == GATE_UNAVAILABLE) {
		if (c == 'r' || c == 'R' || c == '\r' || c == '\n') {
			gui_login_init();
			gui_mark_dirty();
		}
		return 1;
	}

	if (c == '\t' || c == 27) {
		if (mode == GATE_LOGIN) {
			focus = !focus;
			gui_mark_dirty();
		} else if (mode == GATE_SETUP_2 && c == 27) {
			clear_buf(confirm, &confirm_len);
			mode = GATE_SETUP_1;
			failed = 0;
			set_notice(NULL, 0);
			gui_mark_dirty();
		}
		return 1;
	}
	if (c == '\r' || c == '\n') {
		if (mode == GATE_LOGIN) {
			if (focus == 0) {
				if (!username_len) {
					failed = 1;
					set_notice(gui_l("Enter a user name",
							 "请输入用户名"), 0);
					gui_mark_dirty();
				} else {
					focus = 1;
					failed = 0;
					gui_mark_dirty();
				}
			} else {
				submit_login();
			}
		} else if (mode == GATE_SETUP_1) {
			submit_setup_1();
		} else if (mode == GATE_SETUP_2) {
			submit_setup_2();
		} else if (mode == GATE_LOCKED) {
			submit_lock();
		}
		return 1;
	}
	if (c == '\b' || c == 127) {
		if (mode == GATE_LOGIN && focus == 0) {
			if (username_len) {
				username_len--;
				username[username_len] = '\0';
				failed = 0;
				set_notice(NULL, 0);
				gui_mark_dirty();
			}
			return 1;
		}
		if (mode == GATE_SETUP_2) {
			if (confirm_len) {
				confirm_len--;
				confirm[confirm_len] = '\0';
				failed = 0;
				gui_mark_dirty();
			}
			return 1;
		}
		buf = password;
		len = &password_len;
		if (*len) {
			(*len)--;
			buf[*len] = '\0';
			failed = 0;
			set_notice(NULL, 0);
			gui_mark_dirty();
		}
		return 1;
	}
	if (c < 32 || c > 126)
		return 1;

	if (mode == GATE_LOGIN && focus == 0) {
		if (username_char(c) && username_len < IO_AUTH_NAME_MAX) {
			username[username_len++] = (char)c;
			username[username_len] = '\0';
			failed = 0;
			set_notice(NULL, 0);
			gui_mark_dirty();
		}
		return 1;
	}
	if (mode == GATE_SETUP_2) {
		buf = confirm;
		len = &confirm_len;
	} else {
		buf = password;
		len = &password_len;
	}
	if (*len < IO_AUTH_PASSWORD_MAX) {
		buf[*len] = (char)c;
		(*len)++;
		buf[*len] = '\0';
		failed = 0;
		if (mode != GATE_LOGIN)
			set_notice(NULL, 0);
		gui_mark_dirty();
	}
	return 1;
}

static void draw_header(int x, int y, int cw, const char *subtitle)
{
	int accent = 0x60cdff;
	int left = x + gui_scale_px(36);
	int top = y + gui_scale_px(28);
	int box = gui_scale_px(38);
	int iw = gfx_text_width_size("I", FONT_PX_TITLE);
	int lh = font_line_height(FONT_PX_TITLE);

	gui_fill_round_rect(left, top, box, box, gui_scale_px(10), 0x2f7df6);
	gfx_text_bold_size_transparent(left + (box - iw) / 2,
				       top + (box - lh) / 2, "I",
				       0xffffff, FONT_PX_TITLE);
	gfx_text_bold_size_transparent(left + box + gui_scale_px(12),
				       top - gui_scale_px(1), "IronOS",
				       0xf5f8ff, FONT_PX_SUBTITLE);
	gfx_text_size_transparent(left + box + gui_scale_px(13),
				  top + gui_scale_px(26), subtitle,
				  0x91a6c1, FONT_PX_CAPTION);
	gfx_fill(x + gui_scale_px(1), y + gui_scale_px(84),
		 cw - gui_scale_px(2), 1, 0x2c3e55);
	(void)accent;
}

static void draw_field(int x, int y, int w, const char *text, u32 len,
		       int mask, int focused, int error)
{
	int h = gui_scale_px(42);
	int pad = gui_scale_px(14);
	int lh = font_line_height(FONT_PX_BODY);
	int ty = y + (h - lh) / 2;
	u32 i;

	gui_fill_round_rect(x, y, w, h, gui_scale_px(8), 0x0c1521);
	gui_round_rect_outline(x, y, w, h, gui_scale_px(8),
			       error ? 0xd86a6a :
			       (focused ? 0x60cdff : 0x33475e), 1);
	if (mask) {
		int cx = x + pad;
		int cy = y + h / 2;
		u32 maxdots = (u32)((w - pad * 2 - gui_scale_px(16)) /
				    gui_scale_px(12));

		if (len > maxdots)
			len = maxdots;
		for (i = 0; i < len; i++)
			gui_fill_circle(cx + (int)i * gui_scale_px(12), cy,
					gui_scale_px(3), 0xe8f1ff);
		if (focused) {
			int caret = cx + (int)len * gui_scale_px(12);

			gfx_fill(caret, y + gui_scale_px(10), 2,
				 h - gui_scale_px(20), 0x60cdff);
		}
	} else {
		const char *shown = len ? text : "";
		int tw = gfx_text_width_size(shown, FONT_PX_BODY);

		if (len)
			gfx_text_size_transparent(x + pad, ty, shown,
						  0xf2f7ff, FONT_PX_BODY);
		else
			gfx_text_size_transparent(x + pad, ty,
						  gui_l("User name",
							"用户名"),
						  0x5d718a, FONT_PX_BODY);
		if (focused) {
			int caret = x + pad + tw + gui_scale_px(2);

			if (caret > x + w - pad)
				caret = x + w - pad;
			gfx_fill(caret, y + gui_scale_px(10), 2,
				 h - gui_scale_px(20), 0x60cdff);
		}
	}
}

static void draw_label(int x, int y, const char *text)
{
	gfx_text_size_transparent(x, y, text, 0xa9bdd6, FONT_PX_CAPTION);
}

static void draw_status(int x, int y, int cw)
{
	const char *text;

	if (!notice[0])
		return;
	text = notice;
	gfx_text_size_transparent(x + (cw - gfx_text_width_size(
				     text, FONT_PX_BODY)) / 2, y, text,
				  notice_ok ? 0x7fda9c : 0xff8f8f,
				  FONT_PX_BODY);
}

static void paint_login(int x, int y, int cw, int ch)
{
	int left = x + gui_scale_px(40);
	int w = cw - gui_scale_px(80);
	int yy = y + gui_scale_px(112);
	int lh_body = font_line_height(FONT_PX_BODY);

	draw_header(x, y, cw, gui_l("Sign in to your desktop",
				    "登录到桌面"));
	gfx_text_bold_size_transparent(left, yy,
				       gui_l("Sign in", "登录"),
				       0xf5f8ff, FONT_PX_SUBTITLE);
	gfx_text_size_transparent(left, yy + gui_scale_px(30),
				  gui_l("Enter your user name and password",
					"输入用户名和密码，进入 IronOS 桌面"),
				  0x8ea3bd, FONT_PX_CAPTION);

	draw_label(left, yy + gui_scale_px(60),
		   gui_l("User name", "用户名"));
	draw_field(left, yy + gui_scale_px(80), w, username, username_len,
		   0, focus == 0, failed && focus == 0);

	draw_label(left, yy + gui_scale_px(138),
		   gui_l("Password", "密码"));
	draw_field(left, yy + gui_scale_px(158), w, password, password_len,
		   1, focus == 1, failed && focus == 1);

	draw_status(x, yy + gui_scale_px(214), cw);
	gfx_text_size_transparent(left,
				  y + ch - gui_scale_px(38),
				  gui_l("Tab: switch field   Enter: continue",
					"Tab 切换输入框 · Enter 确认"),
				  0x7087a3, FONT_PX_CAPTION);
	(void)lh_body;
}

static void paint_setup(int x, int y, int cw, int ch, int step)
{
	int left = x + gui_scale_px(40);
	int w = cw - gui_scale_px(80);
	int yy = y + gui_scale_px(112);
	char stepbuf[64];
	const char *buf;
	u32 len;

	snprintf(stepbuf, sizeof(stepbuf), gui_l("First boot - step %d of 2",
						"首次启动 · 第 %d 步 / 共 2 步"),
		 step);
	draw_header(x, y, cw, stepbuf);
	gfx_text_bold_size_transparent(left, yy,
				       step == 1 ?
				       gui_l("Set root password",
					     "设置 root 密码") :
				       gui_l("Confirm root password",
					     "再次输入 root 密码"),
				       0xf5f8ff, FONT_PX_SUBTITLE);
	gfx_text_size_transparent(left, yy + gui_scale_px(30),
				  step == 1 ?
				  gui_l("This account owns the system and /iron permissions",
					"该账户拥有系统管理权限，凭据保存在 /iron") :
				  gui_l("Type the same password again",
					"请再次输入刚才设置的密码"),
				  0x8ea3bd, FONT_PX_CAPTION);

	if (step == 1) {
		draw_label(left, yy + gui_scale_px(64),
			   gui_l("New password (8 to 63 characters)",
				 "新密码（8 到 63 个字符）"));
		draw_field(left, yy + gui_scale_px(86), w, password,
			   password_len, 1, 1, failed && !notice_ok);
		draw_status(x, yy + gui_scale_px(146), cw);
		gfx_text_size_transparent(left,
					  y + ch - gui_scale_px(38),
					  gui_l("Enter: continue (minimum 8 characters)",
						"输入至少 8 个字符，按 Enter 继续"),
					  0x7087a3, FONT_PX_CAPTION);
	} else {
		buf = confirm;
		len = confirm_len;
		draw_label(left, yy + gui_scale_px(64),
			   gui_l("Confirm password", "确认密码"));
		draw_field(left, yy + gui_scale_px(86), w, buf, len, 1, 1,
			   failed && !notice_ok);
		draw_status(x, yy + gui_scale_px(146), cw);
		gfx_text_size_transparent(left,
					  y + ch - gui_scale_px(38),
					  gui_l("Enter: save   Esc: go back",
						"Enter 保存 · Esc 返回上一步"),
					  0x7087a3, FONT_PX_CAPTION);
	}
}

static void paint_locked(int x, int y, int cw, int ch)
{
	int left = x + gui_scale_px(40);
	int w = cw - gui_scale_px(80);
	int yy = y + gui_scale_px(112);
	char line[96];

	draw_header(x, y, cw, gui_l("Desktop locked", "桌面已锁定"));
	gfx_text_bold_size_transparent(left, yy,
				       gui_l("IronOS locked", "IronOS 已锁定"),
				       0xf5f8ff, FONT_PX_SUBTITLE);
	snprintf(line, sizeof(line), gui_l("Sign in as %s", "登录身份：%s"),
		 username[0] ? username : "root");
	gfx_text_size_transparent(left, yy + gui_scale_px(32), line,
				  0x8ea3bd, FONT_PX_CAPTION);
	draw_field(left, yy + gui_scale_px(62), w, password, password_len,
		   1, 1, failed);
	draw_status(x, yy + gui_scale_px(122), cw);
	gfx_text_size_transparent(left,
				  y + ch - gui_scale_px(38),
				  gui_l("Type password and press Enter",
					"输入密码后按回车解锁"),
				  0x7087a3, FONT_PX_CAPTION);
}

static void paint_unavailable(int x, int y, int cw, int ch)
{
	int left = x + gui_scale_px(40);
	int yy = y + gui_scale_px(112);
	char buf[160];

	draw_header(x, y, cw, gui_l("Authentication unavailable",
				    "凭据服务不可用"));
	gfx_text_bold_size_transparent(left, yy,
				       gui_l("Need a writable ext2 volume",
					     "需要可写的 ext2 数据卷"),
				       0xf5f8ff, FONT_PX_SUBTITLE);
	snprintf(buf, sizeof(buf), gui_l("Mount /iron is not available (error %d).",
					 "未找到挂载点 /iron（错误码 %d）。"),
		 auth_error);
	gfx_text_size_transparent(left, yy + gui_scale_px(38), buf,
				  0xd5e2f2, FONT_PX_BODY);
	gfx_text_size_transparent(left, yy + gui_scale_px(64),
				  gui_l("Attach an ext2 data disk, then press R to retry.",
					"请附加一个 ext2 数据盘，然后按 R 重试。"),
				  0x8ea3bd, FONT_PX_BODY);
	gfx_text_size_transparent(left, yy + gui_scale_px(90),
				  gui_l("The desktop stays locked until an account is set up.",
					"在设置账户密码之前，桌面保持锁定。"),
				  0x8ea3bd, FONT_PX_CAPTION);
	gfx_text_size_transparent(left,
				  y + ch - gui_scale_px(38),
				  "R / Enter: retry",
				  0x7087a3, FONT_PX_CAPTION);
}

void gui_lock_paint(void)
{
	int sw = (int)gfx_width();
	int sh = (int)gfx_height();
	int cw;
	int ch;
	int x;
	int y;

	gfx_set_clip(0, 0, sw, sh);
	draw_wallpaper();
	gfx_blend_fill(0, 0, sw, sh, 0x060b14, 112);

	cw = gui_scale_px(500);
	if (cw > sw - gui_scale_px(32))
		cw = sw - gui_scale_px(32);
	switch (mode) {
	case GATE_LOGIN:
		ch = 430;
		break;
	case GATE_SETUP_1:
		ch = 370;
		break;
	case GATE_SETUP_2:
		ch = 370;
		break;
	case GATE_LOCKED:
		ch = 330;
		break;
	case GATE_UNAVAILABLE:
		ch = 330;
		break;
	default:
		ch = 330;
		break;
	}
	ch = gui_scale_px(ch);
	if (ch > sh - gui_scale_px(32))
		ch = sh - gui_scale_px(32);
	x = (sw - cw) / 2;
	y = (sh - ch) / 2;

	gui_draw_shadow(x - gui_scale_px(8), y + gui_scale_px(10),
			cw + gui_scale_px(16), ch, gui_scale_px(18),
			gui_scale_px(22), 110);
	gui_fill_round_rect(x, y, cw, ch, gui_scale_px(18), 0x172334);
	gui_round_rect_outline(x, y, cw, ch, gui_scale_px(18), 0x354a63, 1);
	gfx_fill(x + gui_scale_px(18), y + 1, cw - gui_scale_px(36), 1,
		 0x4e6a8c);

	switch (mode) {
	case GATE_LOGIN:
		paint_login(x, y, cw, ch);
		break;
	case GATE_SETUP_1:
		paint_setup(x, y, cw, ch, 1);
		break;
	case GATE_SETUP_2:
		paint_setup(x, y, cw, ch, 2);
		break;
	case GATE_LOCKED:
		paint_locked(x, y, cw, ch);
		break;
	case GATE_UNAVAILABLE:
		paint_unavailable(x, y, cw, ch);
		break;
	default:
		break;
	}
	gfx_present();
}
