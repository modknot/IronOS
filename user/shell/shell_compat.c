/* SPDX-License-Identifier: GPL-2.0 */
#include <ironos/syscall.h>
#include <kernel/errno.h>
#include <kernel/gui.h>

int gui_lock_screen(void)
{
	long r = ironos_desktop_cmd(IRONOS_DESKTOP_CMD_LOCK, (const void *)1,
				    NULL, 0);

	return r > 0 ? 0 : -ENODEV;
}

void gui_perf_read(struct gui_perf_stats *out)
{
	if (out)
		(void)ironos_desktop_cmd(IRONOS_DESKTOP_CMD_PERF, NULL, out,
					 sizeof(*out));
}

const char *gui_settings_status(void)
{
	return "stored in /disk/SETTINGS.CFG";
}

int gui_settings_load(void)
{
	return -1;
}

int gui_settings_save(void)
{
	return -1;
}

int gui_settings_reset(void)
{
	return -1;
}
