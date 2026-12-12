/* SPDX-License-Identifier: GPL-2.0 */
#include <ironos/syscall.h>

extern const char *ironos_message(void);

__attribute__((noreturn)) void _start(void)
{
	const char *message = ironos_message();
	size_t length = 0;

	while (message[length])
		length++;
	(void)ironos_write(message, length);
	ironos_exit();
}
