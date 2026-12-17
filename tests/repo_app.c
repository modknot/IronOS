/* SPDX-License-Identifier: GPL-2.0 */
#include <ironos/start.h>
#include <ironos/syscall.h>

#ifndef REPO_VERSION
#define REPO_VERSION 1
#endif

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

static void put_number(long value)
{
	char digits[24];
	int count = 0;

	while (value > 0) {
		digits[count++] = (char)('0' + value % 10);
		value /= 10;
	}
	while (count--)
		(void)ironos_write(&digits[count], 1);
}

__attribute__((noreturn)) void _start(struct ironos_start *start)
{
	(void)start;
	put_text("repoapp: version ");
	put_number(REPO_VERSION);
	put_text("\n");
	ironos_exit_code(0);
}