/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_POSIX_INTERNAL_H
#define _IRONOS_POSIX_INTERNAL_H

#include <ironos/native.h>
#include <errno.h>
#include <sys/types.h>

#define POSIX_KEYS 32

struct posix_thread;

struct posix_tcb {
	void *self;
	int err;
	int pad;
	struct posix_thread *thread;
	void *keys[POSIX_KEYS];
};

static inline long posix_ret(long ret)
{
	if (ret < 0) {
		errno = (int)(-ret);
		return -1;
	}
	return ret;
}

static inline void *posix_ptr(long ret)
{
	if (ret < 0) {
		errno = (int)(-ret);
		return 0;
	}
	return (void *)(uintptr_t)ret;
}

#endif
