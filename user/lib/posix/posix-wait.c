/* SPDX-License-Identifier: GPL-2.0 */
#include "posix-internal.h"
#include <sys/wait.h>

pid_t waitpid(pid_t pid, int *status, int options)
{
	unsigned int code = 0;
	long r;

	if (options & WNOHANG) {
		r = ironos_trywait((long)pid, &code);
		if (r == 0) {
			if (status)
				*status = 0;
			return 0;
		}
	} else {
		r = ironos_wait((long)pid, &code);
	}
	if (r < 0) {
		errno = (int)(-r);
		return -1;
	}
	if (status)
		*status = (int)((code & 0xff) << 8);
	return (pid_t)r;
}

pid_t wait(int *status)
{
	return waitpid(-1, status, 0);
}
