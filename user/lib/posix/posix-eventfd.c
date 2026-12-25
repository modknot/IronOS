/* SPDX-License-Identifier: GPL-2.0 */
#include "posix-internal.h"
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <string.h>
#include <sys/eventfd.h>
#include <time.h>
#include <unistd.h>

struct eventfd_obj {
	int refs;
	volatile int lock;
	unsigned long long counter;
	int semaphore;
	int flags;
};

static struct eventfd_obj efd_objs[16];

static void efd_lock(struct eventfd_obj *o)
{
	while (__atomic_test_and_set(&o->lock, __ATOMIC_ACQUIRE))
		(void)ironos_sleep(0);
}

static void efd_unlock(struct eventfd_obj *o)
{
	__atomic_clear(&o->lock, __ATOMIC_RELEASE);
}

static struct eventfd_obj *efd_get(long handle)
{
	if (handle < 0 || handle >= 16 || !efd_objs[handle].refs)
		return 0;
	return &efd_objs[handle];
}

int eventfd(unsigned int initval, int flags)
{
	int idx = -1;
	int fd;

	for (int i = 0; i < 16; i++) {
		if (!efd_objs[i].refs) {
			idx = i;
			break;
		}
	}
	if (idx < 0) {
		errno = EMFILE;
		return -1;
	}
	fd = posix_fd_install(3, POSIX_FD_EVENTFD, idx);
	if (fd < 0) {
		errno = EMFILE;
		return -1;
	}
	memset(&efd_objs[idx], 0, sizeof(efd_objs[idx]));
	efd_objs[idx].refs = 1;
	efd_objs[idx].counter = initval;
	efd_objs[idx].semaphore = (flags & EFD_SEMAPHORE) ? 1 : 0;
	efd_objs[idx].flags = flags & (EFD_NONBLOCK | EFD_CLOEXEC);
	return fd;
}

int posix_eventfd_addref(long handle)
{
	struct eventfd_obj *o = efd_get(handle);

	if (!o)
		return -1;
	efd_lock(o);
	o->refs++;
	efd_unlock(o);
	return 0;
}

int posix_eventfd_release(long handle)
{
	struct eventfd_obj *o = efd_get(handle);

	if (!o)
		return -1;
	efd_lock(o);
	if (o->refs > 0)
		o->refs--;
	efd_unlock(o);
	return 0;
}

int posix_eventfd_getflags(long handle)
{
	struct eventfd_obj *o = efd_get(handle);

	return o ? (o->flags & O_NONBLOCK) : 0;
}

int posix_eventfd_setflags(long handle, int flags)
{
	struct eventfd_obj *o = efd_get(handle);

	if (!o)
		return -1;
	o->flags = (o->flags & ~O_NONBLOCK) | (flags & O_NONBLOCK);
	return 0;
}

int posix_eventfd_revents(long handle, int events)
{
	struct eventfd_obj *o = efd_get(handle);
	int revents = 0;

	if (!o)
		return POLLNVAL;
	efd_lock(o);
	if (o->counter > 0 && (events & (POLLIN | POLLRDNORM)))
		revents |= POLLIN;
	efd_unlock(o);
	if (events & (POLLOUT | POLLWRNORM))
		revents |= POLLOUT;
	return revents;
}

ssize_t posix_eventfd_read(long handle, void *buf, size_t count)
{
	struct eventfd_obj *o = efd_get(handle);
	unsigned long long val;

	if (!o || !buf || count < 8) {
		errno = !buf ? EFAULT : EINVAL;
		return -1;
	}
	for (;;) {
		int nb;

		efd_lock(o);
		if (o->counter > 0) {
			if (o->semaphore) {
				val = 1;
				o->counter--;
			} else {
				val = o->counter;
				o->counter = 0;
			}
			efd_unlock(o);
			memcpy(buf, &val, 8);
			return 8;
		}
		nb = (o->flags & O_NONBLOCK) != 0;
		efd_unlock(o);
		if (nb) {
			errno = EAGAIN;
			return -1;
		}
		(void)ironos_sleep(1);
	}
}

ssize_t posix_eventfd_write(long handle, const void *buf, size_t count)
{
	struct eventfd_obj *o = efd_get(handle);
	unsigned long long val;

	if (!o || !buf || count < 8) {
		errno = !buf ? EFAULT : EINVAL;
		return -1;
	}
	memcpy(&val, buf, 8);
	if (val == ~0ULL) {
		errno = EINVAL;
		return -1;
	}
	for (;;) {
		int nb;

		efd_lock(o);
		if (o->counter <= ~0ULL - val) {
			o->counter += val;
			efd_unlock(o);
			return 8;
		}
		nb = (o->flags & O_NONBLOCK) != 0;
		efd_unlock(o);
		if (nb) {
			errno = EAGAIN;
			return -1;
		}
		(void)ironos_sleep(1);
	}
}
