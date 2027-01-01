/* SPDX-License-Identifier: GPL-2.0 */
#include <ironos/io/auth.h>
#include <ironos/io/errno.h>
#include <ironos/io/gfx.h>
#include <ironos/io/gui.h>
#include <ironos/io/print.h>
#include <ironos/io/time.h>
#include <ironos/io/shell.h>
#include <ironos/io/string.h>
#include <ironos/io/system.h>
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
static char locale_note[128];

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

int gui_login_needs_setup(void)
{
	return mode == GATE_SETUP_1 || mode == GATE_SETUP_2;
}

void gui_lock_set_locale_notice(const char *text)
{
	if (!text) {
		locale_note[0] = '\0';
		return;
	}
	strncpy(locale_note, text, sizeof(locale_note) - 1);
	locale_note[sizeof(locale_note) - 1] = '\0';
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
	locale_note[0] = '\0';
	attempts = 0;
	lock_until = 0;
	auth_error = 0;
	session_user[0] = '\0';

	/* The CI test image auto-opens the terminal; keep the gate out of its input path. */
	if (io_sysctl(100, NULL, NULL, 0) > 0) {
		locked = 0;
		mode = GATE_NONE;
		return;
	}

	status = io_auth_database_load();
	if (status == 0) {
		strcpy(username, IO_AUTH_ROOT_NAME);
		username_len = (u32)strlen(username);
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
			strcpy(username, IO_AUTH_ROOT_NAME);
			username_len = (u32)strlen(username);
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
	strcpy(username, IO_AUTH_ROOT_NAME);
	username_len = (u32)strlen(username);
	focus = 1;
	attempts = 0;
	lock_until = 0;
	failed = 0;
	set_notice(gui_l("Overlord password saved. Sign in.",
			 "overlord 密码已设置，请输入密码登录"), 1);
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

static void draw_centered(int x, int cw, int y, const char *text, u32 color, int px)
{
	int tw = gfx_text_width_size(text, px);

	gfx_text_size_transparent(x + (cw - tw) / 2, y, text, color, px);
}

static void draw_avatar(int x, int y, int cw)
{
	int cx = x + cw / 2;
	int cy = y + gui_scale_px(66);
	int r = gui_scale_px(34);

	gui_fill_circle(cx, cy, r, gui_accent_color());
	gui_fill_circle(cx, cy - gui_scale_px(8), gui_scale_px(11), 0xffffff);
	gui_fill_round_rect(cx - gui_scale_px(17), cy + gui_scale_px(7),
			    gui_scale_px(34), gui_scale_px(22),
			    gui_scale_px(11), 0xffffff);
}

static void draw_field(int x, int y, int w, const char *text, u32 len,
		       int mask, int focused, int error)
{
	int h = gui_scale_px(40);
	int pad = gui_scale_px(13);
	int lh = font_line_height(FONT_PX_BODY);
	int ty = y + (h - lh) / 2;
	u32 i;

	gui_fill_round_rect(x, y, w, h, FLUENT_RADIUS_CONTROL,
			    gui_theme_surface());
	gui_round_rect_outline(x, y, w, h, FLUENT_RADIUS_CONTROL,
			       error ? 0xc42b1c :
			       (focused ? COL_ACCENT : gui_theme_active_stroke()),
			       focused ? 2 : 1);
	gfx_blend_fill(x + pad, y + h - 1, w - pad * 2, 1,
		       error ? 0xc42b1c :
		       (focused ? COL_ACCENT : gui_theme_muted()), 90);
	if (mask) {
		int cx = x + pad + gui_scale_px(4);
		int cy = y + h / 2;
		u32 maxdots = (u32)((w - pad * 2 - gui_scale_px(16)) /
				    gui_scale_px(12));

		if (len > maxdots)
			len = maxdots;
		for (i = 0; i < len; i++)
			gui_fill_circle(cx + (int)i * gui_scale_px(12), cy,
					gui_scale_px(3), gui_theme_text());
		if (focused) {
			int caret = cx + (int)len * gui_scale_px(12);

			gfx_fill(caret, y + gui_scale_px(10), 2,
				 h - gui_scale_px(20), COL_ACCENT);
		}
	} else {
		const char *shown = len ? text : "";
		int tw = gfx_text_width_size(shown, FONT_PX_BODY);

		if (len)
			gfx_text_size_transparent(x + pad, ty, shown,
						  gui_theme_text(), FONT_PX_BODY);
		else
			gfx_text_size_transparent(x + pad, ty,
						  gui_l("User name", "用户名"),
						  gui_theme_muted(), FONT_PX_BODY);
		if (focused) {
			int caret = x + pad + tw + gui_scale_px(2);

			if (caret > x + w - pad)
				caret = x + w - pad;
			gfx_fill(caret, y + gui_scale_px(10), 2,
				 h - gui_scale_px(20), COL_ACCENT);
		}
	}
}

static void draw_label(int x, int y, const char *text)
{
	gfx_text_size_transparent(x, y, text, gui_theme_muted(), FONT_PX_CAPTION);
}

static void draw_status(int x, int y, int cw)
{
	if (!notice[0])
		return;
	draw_centered(x, cw, y, notice, notice_ok ? 0x0f7b0f : 0xc42b1c, FONT_PX_BODY);
}

/*
 * Shared geometry for painting and pointer hit testing.  The gate buttons
 * sit in the band between the status line and the keyboard hint.
 */
struct gate_rect {
	int x;
	int y;
	int w;
	int h;
};

struct gate_layout {
	struct gate_rect card;
	struct gate_rect user_field;
	struct gate_rect pass_field;
	struct gate_rect primary;
	struct gate_rect secondary;
};

enum gate_button {
	GB_NONE = 0,
	GB_PRIMARY,
	GB_SECONDARY,
};

static int gate_hover;

static void gate_geometry(struct gate_layout *g)
{
	int sw = (int)gfx_width();
	int sh = (int)gfx_height();
	int cw;
	int ch;
	int x;
	int y;
	int left;
	int w;
	int yy;

	memset(g, 0, sizeof(*g));
	cw = gui_scale_px(460);
	if (cw > sw - gui_scale_px(32))
		cw = sw - gui_scale_px(32);
	switch (mode) {
	case GATE_LOGIN:
		ch = 470;
		break;
	case GATE_SETUP_1:
	case GATE_SETUP_2:
		ch = 436;
		break;
	case GATE_LOCKED:
		ch = 340;
		break;
	case GATE_UNAVAILABLE:
		ch = 360;
		break;
	default:
		ch = 340;
		break;
	}
	ch = gui_scale_px(ch);
	if (ch > sh - gui_scale_px(32))
		ch = sh - gui_scale_px(32);
	x = (sw - cw) / 2;
	y = (sh - ch) / 2;
	g->card.x = x;
	g->card.y = y;
	g->card.w = cw;
	g->card.h = ch;

	left = x + gui_scale_px(40);
	w = cw - gui_scale_px(80);
	yy = y + gui_scale_px(120);
	switch (mode) {
	case GATE_LOGIN:
		g->user_field.x = left;
		g->user_field.y = yy + gui_scale_px(92);
		g->user_field.w = w;
		g->user_field.h = gui_scale_px(40);
		g->pass_field.x = left;
		g->pass_field.y = yy + gui_scale_px(170);
		g->pass_field.w = w;
		g->pass_field.h = gui_scale_px(40);
		break;
	case GATE_SETUP_1:
	case GATE_SETUP_2:
		g->pass_field.x = left;
		g->pass_field.y = yy + gui_scale_px(126);
		g->pass_field.w = w;
		g->pass_field.h = gui_scale_px(40);
		break;
	case GATE_LOCKED:
		g->pass_field.x = left;
		g->pass_field.y = yy + gui_scale_px(94);
		g->pass_field.w = w;
		g->pass_field.h = gui_scale_px(40);
		break;
	default:
		break;
	}
	g->primary.x = x + cw - gui_scale_px(40) - gui_scale_px(120);
	g->primary.y = y + ch - gui_scale_px(92);
	g->primary.w = gui_scale_px(120);
	g->primary.h = gui_scale_px(36);
	g->secondary.x = left;
	g->secondary.y = g->primary.y;
	g->secondary.w = gui_scale_px(104);
	g->secondary.h = gui_scale_px(36);
}

static int gate_rect_hit(const struct gate_rect *r, int x, int y)
{
	return r->w > 0 && r->h > 0 &&
	       x >= r->x && x < r->x + r->w &&
	       y >= r->y && y < r->y + r->h;
}

static int gate_hover_for(const struct gate_layout *g, int x, int y)
{
	if (gate_rect_hit(&g->primary, x, y))
		return GB_PRIMARY;
	if (mode == GATE_SETUP_2 && gate_rect_hit(&g->secondary, x, y))
		return GB_SECONDARY;
	return GB_NONE;
}

static void draw_gate_button(const struct gate_rect *r, const char *label,
			     int primary, int hover)
{
	u32 fill = primary ? COL_ACCENT :
		(hover ? gui_theme_control_hover() : gui_theme_card());
	u32 fg = primary ? 0xffffff : gui_theme_text();
	int tw = gfx_text_width_size(label, FONT_PX_CAPTION);

	gui_fill_round_rect(r->x, r->y, r->w, r->h, FLUENT_RADIUS_CONTROL,
			    primary && hover ?
			    gui_color_lighten(COL_ACCENT, 10) : fill);
	if (!primary)
		gui_round_rect_outline(r->x, r->y, r->w, r->h,
				       FLUENT_RADIUS_CONTROL,
				       hover ? COL_ACCENT :
				       gui_theme_active_stroke(), 1);
	gfx_text_size_transparent(r->x + (r->w - tw) / 2,
				  r->y + (r->h - font_line_height(FONT_PX_CAPTION)) / 2,
				  label, fg, FONT_PX_CAPTION);
}

static void paint_login(const struct gate_layout *g)
{
	int x = g->card.x;
	int y = g->card.y;
	int cw = g->card.w;
	int ch = g->card.h;
	int left = x + gui_scale_px(40);
	int cx = x + cw / 2;
	int yy = y + gui_scale_px(120);
	const char *title = gui_l("Sign in", "登录");

	draw_avatar(x, y, cw);
	gfx_text_bold_size_transparent(cx - gfx_text_width_size(title, FONT_PX_TITLE) / 2,
				       yy, title, gui_theme_text(), FONT_PX_TITLE);
	draw_centered(x, cw, yy + gui_scale_px(34),
		      gui_l("Sign in to your IronOS desktop", "登录到 IronOS 桌面"),
		      gui_theme_muted(), FONT_PX_CAPTION);

	draw_label(left, yy + gui_scale_px(72), gui_l("User name", "用户名"));
	draw_field(g->user_field.x, g->user_field.y, g->user_field.w, username,
		   username_len, 0, focus == 0, failed && focus == 0);
	draw_label(left, yy + gui_scale_px(150), gui_l("Password", "密码"));
	draw_field(g->pass_field.x, g->pass_field.y, g->pass_field.w, password,
		   password_len, 1, focus == 1, failed && focus == 1);

	draw_status(x, yy + gui_scale_px(226), cw);
	draw_gate_button(&g->primary, title, 1, gate_hover == GB_PRIMARY);
	draw_centered(x, cw, y + ch - gui_scale_px(36),
		      gui_l("Tab: switch field   Enter: continue",
			    "Tab 切换输入框 · Enter 确认"),
		      gui_theme_muted(), FONT_PX_CAPTION);
}

static void paint_setup(const struct gate_layout *g, int step)
{
	int x = g->card.x;
	int y = g->card.y;
	int cw = g->card.w;
	int ch = g->card.h;
	int left = x + gui_scale_px(40);
	int cx = x + cw / 2;
	int yy = y + gui_scale_px(120);
	char stepbuf[64];
	const char *title;

	draw_avatar(x, y, cw);
	snprintf(stepbuf, sizeof(stepbuf),
		 gui_l("First boot - step %d of 2", "首次启动 · 第 %d 步 / 共 2 步"),
		 step);
	title = step == 1 ? gui_l("Set overlord password", "设置 overlord 密码") :
			    gui_l("Confirm overlord password", "再次输入 overlord 密码");
	gfx_text_bold_size_transparent(cx - gfx_text_width_size(title, FONT_PX_TITLE) / 2,
				       yy, title, gui_theme_text(), FONT_PX_TITLE);
	draw_centered(x, cw, yy + gui_scale_px(34), stepbuf,
		      gui_theme_muted(), FONT_PX_CAPTION);
	draw_centered(x, cw, yy + gui_scale_px(56),
		      step == 1 ?
		      gui_l("This account owns the system and /iron permissions",
			    "该账户拥有系统管理权限，凭据保存在 /iron") :
		      gui_l("Type the same password again", "请再次输入刚才设置的密码"),
		      gui_theme_muted(), FONT_PX_CAPTION);
	if (locale_note[0])
		draw_centered(x, cw, yy + gui_scale_px(78), locale_note,
			      COL_ACCENT, FONT_PX_CAPTION);

	if (step == 1) {
		draw_label(left, yy + gui_scale_px(106),
			   gui_l("New password (8 to 63 characters)",
				 "新密码（8 到 63 个字符）"));
		draw_field(g->pass_field.x, g->pass_field.y, g->pass_field.w,
			   password, password_len, 1, 1, failed && !notice_ok);
		draw_status(x, yy + gui_scale_px(178), cw);
		draw_gate_button(&g->primary, gui_l("Next", "下一步"), 1,
				 gate_hover == GB_PRIMARY);
		draw_centered(x, cw, y + ch - gui_scale_px(34),
			      gui_l("Click window, type 8+ chars, Enter: continue",
				    "点击窗口并用英文输入法输入，至少 8 位，Enter 继续"),
			      gui_theme_muted(), FONT_PX_CAPTION);
	} else {
		draw_label(left, yy + gui_scale_px(106),
			   gui_l("Confirm password", "确认密码"));
		draw_field(g->pass_field.x, g->pass_field.y, g->pass_field.w,
			   confirm, confirm_len, 1, 1, failed && !notice_ok);
		draw_status(x, yy + gui_scale_px(178), cw);
		draw_gate_button(&g->secondary, gui_l("Back", "上一步"), 0,
				 gate_hover == GB_SECONDARY);
		draw_gate_button(&g->primary, gui_l("Finish", "完成"), 1,
				 gate_hover == GB_PRIMARY);
		draw_centered(x, cw, y + ch - gui_scale_px(34),
			      gui_l("Click window · Enter: save · Esc: go back",
				    "点击窗口并用英文输入法输入 · Enter 保存 · Esc 返回"),
			      gui_theme_muted(), FONT_PX_CAPTION);
	}
}

static void paint_locked(const struct gate_layout *g)
{
	int x = g->card.x;
	int y = g->card.y;
	int cw = g->card.w;
	int ch = g->card.h;
	int left = x + gui_scale_px(40);
	int cx = x + cw / 2;
	int yy = y + gui_scale_px(120);
	const char *title = gui_l("IronOS locked", "IronOS 已锁定");
	char line[96];

	draw_avatar(x, y, cw);
	gfx_text_bold_size_transparent(cx - gfx_text_width_size(title, FONT_PX_TITLE) / 2,
				       yy, title, gui_theme_text(), FONT_PX_TITLE);
	snprintf(line, sizeof(line), gui_l("Sign in as %s", "登录身份：%s"),
		 username[0] ? username : IO_AUTH_ROOT_NAME);
	draw_centered(x, cw, yy + gui_scale_px(36), line,
		      gui_theme_muted(), FONT_PX_CAPTION);
	draw_label(left, yy + gui_scale_px(74), gui_l("Password", "密码"));
	draw_field(g->pass_field.x, g->pass_field.y, g->pass_field.w, password,
		   password_len, 1, 1, failed);
	draw_status(x, yy + gui_scale_px(146), cw);
	draw_gate_button(&g->primary, gui_l("Unlock", "解锁"), 1,
			 gate_hover == GB_PRIMARY);
	draw_centered(x, cw, y + ch - gui_scale_px(34),
		      gui_l("Type password and press Enter", "输入密码后按回车解锁"),
		      gui_theme_muted(), FONT_PX_CAPTION);
}

static void paint_unavailable(const struct gate_layout *g)
{
	int x = g->card.x;
	int y = g->card.y;
	int cw = g->card.w;
	int ch = g->card.h;
	int cx = x + cw / 2;
	int yy = y + gui_scale_px(120);
	const char *title = gui_l("Authentication unavailable", "凭据服务不可用");
	char buf[160];

	draw_avatar(x, y, cw);
	gfx_text_bold_size_transparent(cx - gfx_text_width_size(title, FONT_PX_TITLE) / 2,
				       yy, title, gui_theme_text(), FONT_PX_TITLE);
	draw_centered(x, cw, yy + gui_scale_px(38),
		      gui_l("Need a writable ext2 volume", "需要可写的 ext2 数据卷"),
		      gui_theme_muted(), FONT_PX_BODY);
	snprintf(buf, sizeof(buf),
		 gui_l("Mount /iron is not available (error %d).",
		       "未找到挂载点 /iron（错误码 %d）。"), auth_error);
	draw_centered(x, cw, yy + gui_scale_px(68), buf,
		      gui_theme_text(), FONT_PX_BODY);
	draw_centered(x, cw, yy + gui_scale_px(96),
		      gui_l("Attach an ext2 data disk, then press R to retry.",
			    "请附加一个 ext2 数据盘，然后按 R 重试。"),
		      gui_theme_muted(), FONT_PX_BODY);
	draw_centered(x, cw, yy + gui_scale_px(124),
		      gui_l("The desktop stays locked until an account is set up.",
			    "在设置账户密码之前，桌面保持锁定。"),
		      gui_theme_muted(), FONT_PX_CAPTION);
	draw_gate_button(&g->primary, gui_l("Retry", "重试"), 1,
			 gate_hover == GB_PRIMARY);
	draw_centered(x, cw, y + ch - gui_scale_px(34), "R / Enter: retry",
		      gui_theme_muted(), FONT_PX_CAPTION);
}

void gui_lock_paint(void)
{
	struct gate_layout g;

	gfx_set_clip(0, 0, (int)gfx_width(), (int)gfx_height());
	draw_wallpaper();
	gfx_blend_fill(0, 0, (int)gfx_width(), (int)gfx_height(), 0x050d1c, 96);

	gate_geometry(&g);
	gate_hover = gate_hover_for(&g, cursor_x, cursor_y);
	gfx_blur_area_round(g.card.x, g.card.y, g.card.w, g.card.h,
			    gui_scale_px(12), gui_scale_px(12));
	gui_blend_round_rect(g.card.x, g.card.y, g.card.w, g.card.h,
			     gui_scale_px(12), gui_theme_card(), 244);
	gui_acrylic_noise(g.card.x, g.card.y, g.card.w, g.card.h,
			  gui_scale_px(12), 4);
	gui_round_rect_outline(g.card.x, g.card.y, g.card.w, g.card.h,
			       gui_scale_px(12), gui_theme_stroke(), 1);
	gui_top_highlight(g.card.x, g.card.y, g.card.w, gui_scale_px(12), 28);

	switch (mode) {
	case GATE_LOGIN:
		paint_login(&g);
		break;
	case GATE_SETUP_1:
		paint_setup(&g, 1);
		break;
	case GATE_SETUP_2:
		paint_setup(&g, 2);
		break;
	case GATE_LOCKED:
		paint_locked(&g);
		break;
	case GATE_UNAVAILABLE:
		paint_unavailable(&g);
		break;
	default:
		break;
	}
	gui_lock_present();
}

void gui_lock_pointer_moved(void)
{
	struct gate_layout g;
	int hover;

	if (!locked)
		return;
	gate_geometry(&g);
	hover = gate_hover_for(&g, cursor_x, cursor_y);
	if (hover != gate_hover) {
		gate_hover = hover;
		gui_mark_dirty();
		return;
	}
	gui_mark_cursor_dirty();
}

void gui_lock_click(int x, int y)
{
	struct gate_layout g;

	if (!locked)
		return;
	gate_geometry(&g);
	switch (mode) {
	case GATE_LOGIN:
		if (gate_rect_hit(&g.user_field, x, y)) {
			if (focus != 0) {
				focus = 0;
				gui_mark_dirty();
			}
			return;
		}
		if (gate_rect_hit(&g.pass_field, x, y)) {
			if (focus != 1) {
				focus = 1;
				gui_mark_dirty();
			}
			return;
		}
		if (gate_rect_hit(&g.primary, x, y)) {
			focus = 1;
			submit_login();
		}
		return;
	case GATE_SETUP_1:
		if (gate_rect_hit(&g.primary, x, y))
			submit_setup_1();
		return;
	case GATE_SETUP_2:
		if (gate_rect_hit(&g.secondary, x, y)) {
			clear_buf(confirm, &confirm_len);
			mode = GATE_SETUP_1;
			failed = 0;
			set_notice(NULL, 0);
			gui_mark_dirty();
			return;
		}
		if (gate_rect_hit(&g.primary, x, y))
			submit_setup_2();
		return;
	case GATE_LOCKED:
		if (gate_rect_hit(&g.primary, x, y))
			submit_lock();
		return;
	case GATE_UNAVAILABLE:
		if (gate_rect_hit(&g.primary, x, y)) {
			gui_login_init();
			gui_mark_dirty();
		}
		return;
	default:
		return;
	}
}
