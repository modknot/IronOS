/* SPDX-License-Identifier: GPL-2.0 */
#include <ironos/io/io.h>
#include <ironos/io/errno.h>
#include <ironos/io/fs.h>
#include <ironos/io/print.h>
#include <ironos/io/process.h>
#include <ironos/io/string.h>

#include "shell.h"

#define VNC_PASS_PATH "/iron/cfg/vnc.pass"

static int vnc_name_match(const char *name)
{
	static const char target[] = "vnc.apc";
	size_t i;

	for (; *name; name++) {
		for (i = 0; target[i] && name[i] == target[i]; i++)
			;
		if (!target[i])
			return 1;
	}
	return 0;
}

static long vnc_find_pid(void)
{
	struct io_proc_info list[128];
	long n = io_process_list(list, 128);
	long i;

	for (i = 0; i < n; i++)
		if (vnc_name_match(list[i].name))
			return (long)list[i].pid;
	return -1;
}

static int vnc_read_password(char *out, size_t cap)
{
	long h;
	long n;
	size_t len;

	out[0] = '\0';
	h = io_file_open(VNC_PASS_PATH, IO_OPEN_READ);
	if (h < 0)
		return -1;
	n = io_file_read(h, out, cap - 1);
	(void)io_file_close(h);
	if (n < 0)
		return -1;
	out[n] = '\0';
	len = strlen(out);
	while (len && (out[len - 1] == '\n' || out[len - 1] == '\r'))
		out[--len] = '\0';
	return 0;
}

void cmd_vnc(int argc, char **argv)
{
	if (argc < 2) {
		long pid = vnc_find_pid();

		if (pid > 0)
			io_print("vnc: running (pid %ld), port 5900\n", pid);
		else
			io_print("vnc: stopped (use vnc on [port])\n");
		return;
	}
	if (!strcmp(argv[1], "on") || !strcmp(argv[1], "start")) {
		char pass[16];
		char port[8];
		char *args[6];
		unsigned int p = 5900;
		int narg = 0;
		long pid;
		int has_pass;

		if (io_auth_cred()->uid != 0) {
			io_print("vnc: requires overlord\n");
			return;
		}
		pid = vnc_find_pid();
		if (pid > 0) {
			io_print("vnc: already running (pid %ld)\n", pid);
			return;
		}
		if (argc > 2 && shell_parse_uint(argv[2], &p) == 0) {
			if (p == 0 || p > 65535) {
				io_print("vnc: bad port\n");
				return;
			}
		}
		snprintf(port, sizeof(port), "%u", p);
		has_pass = vnc_read_password(pass, sizeof(pass)) == 0 &&
			   pass[0] != '\0';
		args[narg++] = "vnc.apc";
		args[narg++] = port;
		if (has_pass) {
			args[narg++] = "-p";
			args[narg++] = pass;
		}
		args[narg] = 0;
		pid = io_spawn("/bin/vnc.apc", args);
		if (pid < 0) {
			io_print("vnc: start failed (%ld)\n", pid);
			return;
		}
		io_print("vnc: started on port %u (pid %ld, %s)\n", p, pid,
			 has_pass ? "password required" : "no password");
		return;
	}
	if (!strcmp(argv[1], "off") || !strcmp(argv[1], "stop")) {
		long pid = vnc_find_pid();

		if (io_auth_cred()->uid != 0) {
			io_print("vnc: requires overlord\n");
			return;
		}
		if (pid <= 0) {
			io_print("vnc: not running\n");
			return;
		}
		if (io_kill(pid, 15) < 0)
			io_print("vnc: stop failed\n");
		else
			io_print("vnc: stopped (pid %ld)\n", pid);
		return;
	}
	if (!strcmp(argv[1], "passwd") || !strcmp(argv[1], "password")) {
		long h;
		long n;
		size_t len;
		const char *pw;

		if (io_auth_cred()->uid != 0) {
			io_print("vnc: requires overlord\n");
			return;
		}
		if (argc < 3) {
			io_print("usage: vnc passwd <password> (max 8 chars)\n");
			return;
		}
		pw = argv[2];
		len = strlen(pw);
		if (len == 0 || len > 8) {
			io_print("vnc: password must be 1..8 chars\n");
			return;
		}
		(void)io_mkdir("/iron/cfg");
		h = io_file_open(VNC_PASS_PATH, IO_OPEN_WRITE | IO_OPEN_CREATE |
				 IO_OPEN_TRUNC);
		if (h < 0) {
			io_print("vnc: cannot write %s (%ld)\n",
				 VNC_PASS_PATH, h);
			return;
		}
		n = io_file_write(h, pw, len);
		(void)io_fsync(h);
		(void)io_file_close(h);
		if (n != (long)len) {
			io_print("vnc: write failed\n");
			return;
		}
		(void)io_chmod(VNC_PASS_PATH, 0600);
		io_print("vnc: password saved (restart vnc to apply)\n");
		return;
	}
	io_print("usage: vnc [on [port]|off|passwd <pw>]\n");
}
