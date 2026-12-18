/* SPDX-License-Identifier: GPL-2.0 */
#include <kernel/console.h>
#include <kernel/printk.h>
#include <kernel/string.h>
#include <kernel/types.h>

unsigned long irq_save_flags(void);
void irq_restore_flags(unsigned long flags);

int printk(const char *fmt, ...)
{
	char buf[1024];
	va_list args;
	unsigned long flags;
	int len;

	va_start(args, fmt);
	len = vsnprintf(buf, sizeof(buf), fmt, args);
	va_end(args);

	flags = irq_save_flags();
	console_write(buf, strlen(buf));
	irq_restore_flags(flags);

	return len;
}
