/* SPDX-License-Identifier: GPL-2.0 */
#include <ironos/native.h>
#include <ironos/io/io.h>

/* ---- console ---- */
#define VT_CACHE 16
#define VT_WIDTH 160
static char vt_cache[VT_CACHE][VT_WIDTH];

void io_console_write(const char *s, size_t len)
{
	if (s && len)
		ironos_write(s, len);
}

void io_console_clear(void)
{
}

void io_console_register_frame(void (*putc_fn)(char), void (*clear_fn)(void))
{
	(void)putc_fn;
	(void)clear_fn;
}

void io_console_register_dirty(void (*fn)(void))
{
	(void)fn;
}

void io_console_disable_vga(void)
{
}

int io_console_vt_count(void)
{
	long n = ironos_sysinfo_console_count();

	return n > 0 ? (int)n : 0;
}

const char *io_console_vt_line(int index)
{
	int slot;

	if (index < 0)
		return "";
	slot = index % VT_CACHE;
	if (ironos_sysinfo_console_line((unsigned int)index, vt_cache[slot],
					VT_WIDTH) < 0)
		vt_cache[slot][0] = '\0';
	vt_cache[slot][VT_WIDTH - 1] = '\0';
	return vt_cache[slot];
}

long io_write(const void *buffer, size_t length)
{
	return ironos_write(buffer, length);
}

long io_console_read(void *buffer, size_t length)
{
	return ironos_console_read((char *)buffer, length);
}

long io_console_poll(void *buffer, size_t length)
{
	return ironos_console_poll((char *)buffer, length);
}

long io_console_generation(void)
{
	return (long)ironos_console_generation();
}

long io_tty_set_foreground(u32 pid)
{
	return ironos_tty_set_fg(pid);
}

long io_tty_set_login(const char *name)
{
	return ironos_tty_set_login(name);
}

long io_tty_feed(int c)
{
	return ironos_tty_feed(c);
}

long io_tty_enable(int enable)
{
	return ironos_tty_enable(enable);
}

