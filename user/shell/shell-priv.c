/* SPDX-License-Identifier: GPL-2.0 */
#include <ironos/io/print.h>
#include <ironos/io/string.h>

#include "shell.h"

static int cmd_is(const char *cmd, const char *name)
{
	return !strcmp(cmd, name);
}

static int admin_always(const char *cmd)
{
	return cmd_is(cmd, "reboot") || cmd_is(cmd, "poweroff") ||
	       cmd_is(cmd, "suspend") || cmd_is(cmd, "install") ||
	       cmd_is(cmd, "fatls") || cmd_is(cmd, "fatcat") ||
	       cmd_is(cmd, "fatput") || cmd_is(cmd, "fatfs") ||
	       cmd_is(cmd, "ntfsw") || cmd_is(cmd, "beep") ||
	       cmd_is(cmd, "user");
}

static int pkg_needs_overlord(const char *sub)
{
	if (!sub)
		return 0;
	return !strcmp(sub, "install") || !strcmp(sub, "remove") ||
	       !strcmp(sub, "create") || !strcmp(sub, "fetch") ||
	       !strcmp(sub, "repo") || !strcmp(sub, "upgrade") ||
	       !strcmp(sub, "rollback");
}

static int fw_needs_overlord(const char *sub)
{
	if (!sub)
		return 0;
	if (!strcmp(sub, "list") || !strcmp(sub, "conn"))
		return 0;
	return 1;
}

int shell_command_needs_overlord(int argc, char **argv)
{
	const char *cmd;
	const char *sub;

	if (argc < 1 || !argv || !argv[0])
		return 0;
	cmd = argv[0];
	sub = argc > 1 ? argv[1] : NULL;
	if (admin_always(cmd))
		return 1;
	if (cmd_is(cmd, "settings") || cmd_is(cmd, "pdata") ||
	    cmd_is(cmd, "volume") || cmd_is(cmd, "ntp") ||
	    cmd_is(cmd, "dhcp") || cmd_is(cmd, "vnc"))
		return argc > 1;
	if (cmd_is(cmd, "crash") || cmd_is(cmd, "audit"))
		return sub && !strcmp(sub, "clear");
	if (cmd_is(cmd, "fw"))
		return fw_needs_overlord(sub);
	if (cmd_is(cmd, "pkg"))
		return pkg_needs_overlord(sub);
	if (cmd_is(cmd, "label") || cmd_is(cmd, "chown"))
		return argc >= 3;
	if (cmd_is(cmd, "policy"))
		return argc >= 3 && sub && !strcmp(sub, "load");
	return 0;
}

void shell_deny_overlord(const char *cmd)
{
	io_print("%s: permission denied: requires overlord "
		 "(use sudo <command> or su)\n", cmd ? cmd : "command");
	shell_last_status = 126;
}
