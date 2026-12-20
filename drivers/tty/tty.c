/* SPDX-License-Identifier: GPL-2.0 */
#include <kernel/tty.h>
#include <kernel/input.h>
#include <kernel/keyboard.h>
#include <kernel/sched.h>
#include <kernel/string.h>
#include <kernel/uart.h>

#define TTY_INPUT_SIZE 512

static char input_ring[TTY_INPUT_SIZE];
static u32 input_head;
static u32 input_tail;
static u32 input_count;
static u32 tty_fg_pid;
static int tty_input_enabled = 1;
static char login_name[64];

void tty_init(void)
{
	input_head = 0;
	input_tail = 0;
	input_count = 0;
	tty_fg_pid = 0;
	tty_input_enabled = 1;
	login_name[0] = '\0';
}

static void tty_push(char c)
{
	if (input_count >= TTY_INPUT_SIZE)
		return;
	input_ring[input_head] = c;
	input_head = (input_head + 1) % TTY_INPUT_SIZE;
	input_count++;
}

void tty_input_char(int c)
{
	if (c < 0)
		return;
	if (!tty_input_enabled) {
		if (c == 3 && tty_fg_pid)
			task_signal(tty_fg_pid, 2);
		return;
	}
	if (c == 3) {
		if (tty_fg_pid) {
			task_signal(tty_fg_pid, 2);
			return;
		}
		tty_push('^');
		tty_push('C');
		tty_push('\n');
		return;
	}
	tty_push((char)c);
}

int tty_poll_raw(char *buf, size_t size)
{
	size_t n = 0;

	while (n < size && input_count) {
		buf[n++] = input_ring[input_tail];
		input_tail = (input_tail + 1) % TTY_INPUT_SIZE;
		input_count--;
	}
	return (int)n;
}

int tty_poll_serial(void)
{
	int got = 0;

	while (uart_rx_ready()) {
		int c = uart_getc();

		if (c < 0)
			break;
		tty_input_char(c);
		got = 1;
	}
	return got;
}

int tty_poll_idle(void)
{
	int got = 0;
	int c;

	got |= tty_poll_serial();
	if (!input_desktop_claimed()) {
		while ((c = keyboard_getc()) >= 0) {
			tty_input_char(c);
			got = 1;
		}
	}
	return got;
}

void tty_set_fg(u32 pid)
{
	tty_fg_pid = pid;
}

u32 tty_get_fg(void)
{
	return tty_fg_pid;
}

void tty_set_enabled(int enabled)
{
	tty_input_enabled = enabled ? 1 : 0;
	if (!tty_input_enabled) {
		input_count = 0;
		input_head = 0;
		input_tail = 0;
	}
}

int tty_enabled(void)
{
	return tty_input_enabled;
}

void tty_set_login(const char *name)
{
	if (!name) {
		login_name[0] = '\0';
		return;
	}
	strncpy(login_name, name, sizeof(login_name) - 1);
	login_name[sizeof(login_name) - 1] = '\0';
}

const char *tty_get_login(void)
{
	return login_name;
}