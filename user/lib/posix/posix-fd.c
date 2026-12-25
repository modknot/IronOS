/* SPDX-License-Identifier: GPL-2.0 */
#include "posix-internal.h"
#include <string.h>

struct posix_fd_entry {
	int kind;
	long handle;
};

static struct posix_fd_entry fds[OPEN_MAX];
static int fds_ready;

void posix_fds_init(void)
{
	if (fds_ready)
		return;
	memset(fds, 0, sizeof(fds));
	fds[0].kind = POSIX_FD_CONSOLE_IN;
	fds[1].kind = POSIX_FD_CONSOLE_OUT;
	fds[2].kind = POSIX_FD_CONSOLE_OUT;
	fds_ready = 1;
}

int posix_fd_kind(int fd, long *handle)
{
	posix_fds_init();
	if (fd < 0 || fd >= OPEN_MAX || fds[fd].kind == POSIX_FD_NONE)
		return POSIX_FD_NONE;
	if (handle)
		*handle = fds[fd].handle;
	return fds[fd].kind;
}

int posix_fd_install(int start, int kind, long handle)
{
	int fd;

	posix_fds_init();
	for (fd = start; fd < OPEN_MAX; fd++) {
		if (fds[fd].kind == POSIX_FD_NONE) {
			fds[fd].kind = kind;
			fds[fd].handle = handle;
			return fd;
		}
	}
	return -1;
}

int posix_fd_assign(int fd, int kind, long handle)
{
	posix_fds_init();
	if (fd < 0 || fd >= OPEN_MAX)
		return -1;
	fds[fd].kind = kind;
	fds[fd].handle = handle;
	return fd;
}

void posix_fd_clear(int fd)
{
	posix_fds_init();
	if (fd >= 0 && fd < OPEN_MAX) {
		fds[fd].kind = POSIX_FD_NONE;
		fds[fd].handle = 0;
	}
}
