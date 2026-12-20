/* SPDX-License-Identifier: GPL-2.0 */
#include <ironos/syscall.h>
#include <kernel/string.h>
#include <kernel/types.h>

static long spawn_program(const char *path)
{
	char *argv[2];

	argv[0] = (char *)path;
	argv[1] = NULL;
	return ironos_spawn(path, argv);
}

int ironos_main(int argc, char **argv)
{
	long desktop_pid;
	long shell_pid;

	(void)argc;
	(void)argv;
	desktop_pid = spawn_program("/bin/desktop.apc");
	shell_pid = spawn_program("/bin/sh.apc");
	for (;;) {
		unsigned int code = 0;

		if (desktop_pid > 0 && ironos_trywait(desktop_pid, &code) > 0)
			desktop_pid = -1;
		if (shell_pid > 0 && ironos_trywait(shell_pid, &code) > 0)
			shell_pid = -1;
		if (desktop_pid < 0 && shell_pid < 0)
			desktop_pid = spawn_program("/bin/desktop.apc");
		ironos_sleep(100);
	}
}
