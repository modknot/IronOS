/* SPDX-License-Identifier: GPL-2.0 */
#include <ironos/start.h>
#include <ironos/syscall.h>

static size_t text_len(const char *text)
{
	size_t length = 0;

	while (text[length])
		length++;
	return length;
}

static void put_text(const char *text)
{
	(void)ironos_write(text, text_len(text));
}

__attribute__((noreturn)) void _start(struct ironos_start *start)
{
	(void)start;
	put_text("repodep: ready\n");
	ironos_exit_code(0);
}