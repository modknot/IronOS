/* SPDX-License-Identifier: GPL-2.0 */
#include <ironos/io/string.h>
#include <ironos/io/types.h>

#include "shell.h"

int shell_parse_uint(const char *s, u32 *out)
{
	u32 v = 0;

	if (!*s)
		return -1;

	while (*s) {
		if (*s < '0' || *s > '9')
			return -1;
		v = v * 10 + (u32)(*s - '0');
		if (v > 1000000)
			return -1;
		s++;
	}

	*out = v;
	return 0;
}

u32 shell_join_args(int argc, char **argv, int first, char *buf, u32 size)
{
	u32 n = 0;
	int i;

	for (i = first; i < argc; i++) {
		u32 len = (u32)strlen(argv[i]);

		if (n + len + 2 >= size)
			break;
		if (n)
			buf[n++] = ' ';
		memcpy(buf + n, argv[i], len);
		n += len;
	}

	buf[n] = '\0';
	return n;
}
