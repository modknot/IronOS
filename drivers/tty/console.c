/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Output goes to the framebuffer console, the 16550 UART and a VT line
 * ring that the GUI terminal window renders.
 */

#include <kernel/console.h>
#include <kernel/sched.h>
#include <kernel/uart.h>
#include <kernel/vga.h>

#define VT_LINES 64
#define VT_COLS  256

static void (*console_fb_putc)(char);
static void (*console_fb_clear)(void);
static void (*console_panic_fn)(const char *);
static void (*console_dirty)(void);
static volatile u32 console_generation;
static int vga_off;

static char vt_buf[VT_LINES][VT_COLS];
static int vt_head;
static int vt_col;
static u32 vt_total;

static void vt_putc(char c)
{
	char *line = vt_buf[vt_head];

	if (c == '\r') {
		vt_col = 0;
		return;
	}

	if (c == '\n') {
		line[vt_col] = '\0';
		vt_head = (vt_head + 1) % VT_LINES;
		vt_total++;
		vt_col = 0;
		vt_buf[vt_head][0] = '\0';
		return;
	}

	if (c == '\b') {
		if (vt_col > 0) {
			vt_col--;
			line[vt_col] = '\0';
		}
		return;
	}

	if ((unsigned char)c < 32 || (unsigned char)c == 127)
		return;

	if (vt_col < VT_COLS - 1) {
		line[vt_col++] = c;
		line[vt_col] = '\0';
	}
}

void console_register_fb(void (*putc_fn)(char), void (*clear_fn)(void))
{
	console_fb_putc = putc_fn;
	console_fb_clear = clear_fn;
}

void console_detach_fb(void)
{
	console_fb_putc = 0;
	console_fb_clear = 0;
}

void console_register_panic(void (*fn)(const char *))
{
	console_panic_fn = fn;
}

void console_panic_screen(const char *msg)
{
	if (console_panic_fn)
		console_panic_fn(msg);
}

void console_register_dirty(void (*fn)(void))
{
	console_dirty = fn;
}

void console_disable_vga(void)
{
	vga_off = 1;
}

void console_init(void)
{
	uart_init();
	vga_init();
}

void console_write(const char *s, size_t len)
{
	size_t i;

	for (i = 0; i < len; i++) {
		vt_putc(s[i]);
		if (console_fb_putc)
			console_fb_putc(s[i]);
		else if (!vga_off)
			vga_putc(s[i]);
		uart_putc(s[i]);
	}

	console_generation++;
	if (console_dirty)
		console_dirty();
	sched_wake_input();
}

u32 console_generation_get(void)
{
	return console_generation;
}

void console_clear(void)
{
	vt_head = 0;
	vt_col = 0;
	vt_total = 0;
	vt_buf[0][0] = '\0';

	if (console_fb_clear)
		console_fb_clear();
	else
		vga_clear();

	console_generation++;
	if (console_dirty)
		console_dirty();
	sched_wake_input();
}

static int vt_history(void)
{
	int n = (int)(vt_total < VT_LINES ? vt_total : VT_LINES);

	/* The row being typed into already occupies one slot of the ring. */
	if (vt_col > 0 && n == VT_LINES)
		n = VT_LINES - 1;

	return n;
}

int console_vt_count(void)
{
	return vt_history() + (vt_col > 0 ? 1 : 0);
}

const char *console_vt_line(int index)
{
	int h = vt_history();
	int has_current = vt_col > 0;

	if (index < 0 || index >= h + has_current)
		return "";

	if (has_current && index == h)
		return vt_buf[vt_head];

	return vt_buf[(vt_head - h + index + VT_LINES * 2) % VT_LINES];
}
