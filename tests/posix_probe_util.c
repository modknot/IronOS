/* SPDX-License-Identifier: GPL-2.0 */
#include "posix_probe.h"

static size_t text_len(const char *text)
{
	size_t n = 0;

	while (text[n])
		n++;
	return n;
}

void put_text(const char *text)
{
	(void)ironos_write(text, text_len(text));
}

void put_long(long value)
{
	char buf[24];
	int n = 0;
	unsigned long v = value < 0 ? (unsigned long)(-value) : (unsigned long)value;

	if (value < 0)
		put_text("-");
	if (!v) {
		put_text("0");
		return;
	}
	while (v && n < (int)sizeof(buf)) {
		buf[n++] = (char)('0' + v % 10);
		v /= 10;
	}
	while (n--)
		(void)ironos_write(&buf[n], 1);
}

void fail(int code, const char *where)
{
	put_text("posix_probe: FAIL ");
	put_text(where);
	put_text("\n");
	ironos_exit_code(code);
}
