/* SPDX-License-Identifier: GPL-2.0 */
#include <asm/io.h>
#include <kernel/console.h>
#include <kernel/printk.h>
#include <kernel/types.h>
#include <kernel/persist.h>

void panic(const char *fmt, ...)
{
	char buf[512];
	va_list args;

	cli();

	va_start(args, fmt);
	vsnprintf(buf, sizeof(buf), fmt, args);
	va_end(args);

	(void)persist_crash_write(buf);
	console_panic_screen(buf);
	printk("\nKERNEL PANIC: %s\n", buf);
	printk("System halted.\n");

	for (;;)
		hlt();
}

void panic_rust(const char *msg)
{
	panic("rust: %s", msg);
}
