/* SPDX-License-Identifier: GPL-2.0 */
#include <ironos/io/gfx.h>
#include <ironos/io/gui.h>
#include <ironos/io/print.h>
#include <ironos/io/string.h>
#include <ironos/io/types.h>

#include "gui.h"

static char calc_display[32] = "0";
static double calc_acc;
static double calc_cur;
static char calc_pending;
static int calc_fresh = 1;

static const char *calc_labels[20] = {
	"7", "8", "9", "/",
	"4", "5", "6", "*",
	"1", "2", "3", "-",
	"0", ".", "=", "+",
	"C", "<", "%", "+/-",
};

static void calc_format(double v, char *out, size_t cap)
{
	unsigned long long ip;
	unsigned long long frac;
	int neg = v < 0;
	int n;

	if (neg)
		v = -v;
	if (v > 999999999999.0) {
		snprintf(out, cap, "overflow");
		return;
	}
	ip = (unsigned long long)v;
	frac = (unsigned long long)((v - (double)ip) * 1000000.0 + 0.5);
	if (frac >= 1000000ULL) {
		ip++;
		frac = 0;
	}
	if (!frac) {
		snprintf(out, cap, "%s%llu", neg && (ip || frac) ? "-" : "",
			 ip);
		return;
	}
	n = snprintf(out, cap, "%s%llu.%06llu",
		     neg ? "-" : "", ip, frac);
	if (n > 0) {
		size_t len = strlen(out);

		while (len > 0 && out[len - 1] == '0')
			out[--len] = '\0';
		if (len && out[len - 1] == '.')
			out[--len] = '\0';
	}
}

static double calc_parse(const char *s)
{
	double v = 0;
	int neg = 0;
	int frac = 0;
	double div = 1.0;
	const char *p = s;

	if (*p == '-') {
		neg = 1;
		p++;
	}
	while (*p >= '0' && *p <= '9') {
		v = v * 10.0 + (double)(*p - '0');
		p++;
	}
	if (*p == '.') {
		p++;
		while (*p >= '0' && *p <= '9') {
			v = v * 10.0 + (double)(*p - '0');
			div *= 10.0;
			p++;
		}
		frac = 1;
	}
	if (frac)
		v /= div;
	return neg ? -v : v;
}

static void calc_show(double v)
{
	calc_format(v, calc_display, sizeof(calc_display));
}

static double calc_apply(double a, double b, char op)
{
	if (op == '+')
		return a + b;
	if (op == '-')
		return a - b;
	if (op == '*')
		return a * b;
	if (op == '/')
		return b == 0.0 ? 0.0 : a / b;
	return b;
}

static void calc_reset(void)
{
	strcpy(calc_display, "0");
	calc_acc = 0;
	calc_cur = 0;
	calc_pending = 0;
	calc_fresh = 1;
}

static void calc_digit(char c)
{
	size_t len;

	if (calc_fresh) {
		strcpy(calc_display, "0");
		calc_fresh = 0;
	}
	if (!strcmp(calc_display, "0")) {
		calc_display[0] = c;
		calc_display[1] = '\0';
		return;
	}
	len = strlen(calc_display);
	if (len + 1 < sizeof(calc_display)) {
		calc_display[len] = c;
		calc_display[len + 1] = '\0';
	}
}

static void calc_dot(void)
{
	if (calc_fresh) {
		strcpy(calc_display, "0");
		calc_fresh = 0;
	}
	if (!strchr(calc_display, '.')) {
		size_t len = strlen(calc_display);

		if (len + 1 < sizeof(calc_display)) {
			calc_display[len] = '.';
			calc_display[len + 1] = '\0';
		}
	}
}

static void calc_backspace(void)
{
	size_t len;

	if (calc_fresh)
		return;
	len = strlen(calc_display);
	if (len <= 1) {
		strcpy(calc_display, "0");
		calc_fresh = 1;
		return;
	}
	calc_display[len - 1] = '\0';
	if (!strcmp(calc_display, "-")) {
		strcpy(calc_display, "0");
		calc_fresh = 1;
	}
}

static void calc_operator(char op)
{
	if (calc_pending && !calc_fresh) {
		calc_cur = calc_parse(calc_display);
		calc_acc = calc_apply(calc_acc, calc_cur, calc_pending);
		calc_show(calc_acc);
	} else if (!calc_pending) {
		calc_acc = calc_parse(calc_display);
	}
	calc_pending = op;
	calc_fresh = 1;
}

static void calc_equals(void)
{
	if (!calc_pending)
		return;
	calc_cur = calc_parse(calc_display);
	if (calc_pending == '/' && calc_cur == 0.0) {
		strcpy(calc_display, "error");
		calc_pending = 0;
		calc_fresh = 1;
		return;
	}
	calc_acc = calc_apply(calc_acc, calc_cur, calc_pending);
	calc_show(calc_acc);
	calc_pending = 0;
	calc_fresh = 1;
}

int gui_calc_key(char c)
{
	if (c >= '0' && c <= '9') {
		calc_digit(c);
	} else if (c == '.') {
		calc_dot();
	} else if (c == '+' || c == '-' || c == '*' || c == '/') {
		calc_operator(c);
	} else if (c == '=' || c == '\n' || c == '\r') {
		calc_equals();
	} else if (c == 'c' || c == 'C' || c == 27) {
		calc_reset();
	} else if (c == '\b' || c == 127) {
		calc_backspace();
	} else if (c == '%') {
		calc_show(calc_parse(calc_display) / 100.0);
		calc_fresh = 1;
	}
	gui_mark_dirty();
	return 1;
}

static void calc_press(const char *label)
{
	if (!strcmp(label, "+/-")) {
		calc_show(-calc_parse(calc_display));
		calc_fresh = 1;
		gui_mark_dirty();
		return;
	}
	if (!strcmp(label, "<")) {
		calc_backspace();
		gui_mark_dirty();
		return;
	}
	(void)gui_calc_key(label[0]);
}

static void calc_btn_rect(const struct window *w, int index, int *bx, int *by,
			  int *bw, int *bh)
{
	int gap = gui_scale_px(7);
	int pad = gui_scale_px(14);
	int top = gui_scale_px(86);
	int grid_h = w->h - top - gui_scale_px(16);
	int col = index % 4;
	int row = index / 4;

	*bw = (w->w - pad * 2 - gap * 3) / 4;
	*bh = (grid_h - gap * 4) / 5;
	*bx = w->x + pad + col * (*bw + gap);
	*by = w->y + top + row * (*bh + gap);
}

int gui_calc_click(int x, int y)
{
	struct window *w = (top_win && top_win->app == APP_CALCULATOR) ?
		top_win : &calc_win;
	int i;

	for (i = 0; i < 20; i++) {
		int bx, by, bw, bh;

		calc_btn_rect(w, i, &bx, &by, &bw, &bh);
		if (x >= bx && x < bx + bw && y >= by && y < by + bh) {
			calc_press(calc_labels[i]);
			return 1;
		}
	}
	return 1;
}

void paint_calc(const struct window *w)
{
	int x = w->x + gui_scale_px(14);
	int pad = gui_scale_px(14);
	int dw = w->w - pad * 2;
	int dh = gui_scale_px(60);
	int dy = w->y + TITLE_H + gui_scale_px(14);
	int tw;
	int i;

	gfx_fill(w->x + 1, w->y + TITLE_H, w->w - 2,
		 w->h - TITLE_H - 1, COL_BODY);
	gui_fill_round_rect(x, dy, dw, dh, RADIUS_SM,
			    gui_theme_control_fill());
	tw = gfx_text_width_size(calc_display, FONT_PX_SUBTITLE);
	gfx_text_size_transparent(x + dw - gui_scale_px(12) - tw,
				  dy + gui_scale_px(16), calc_display, COL_TEXT,
				  FONT_PX_SUBTITLE);
	for (i = 0; i < 20; i++) {
		int bx, by, bw, bh;
		const char *label = calc_labels[i];
		int lw;
		int special = !strcmp(label, "=") || !strcmp(label, "C");

		calc_btn_rect(w, i, &bx, &by, &bw, &bh);
		gui_fill_round_rect(bx, by, bw, bh, RADIUS_SM,
				    special ? COL_ACCENT :
					      gui_theme_control_fill());
		lw = gfx_text_width_size(label, FONT_PX_BODY);
		gfx_text_size_transparent(bx + (bw - lw) / 2,
					  by + (bh - gui_scale_px(14)) / 2,
					  label, COL_TEXT, FONT_PX_BODY);
	}
}
