/* SPDX-License-Identifier: GPL-2.0 */
#include "posix-internal.h"
#include <sys/mman.h>

void *mmap(void *addr, size_t length, int prot, int flags, int fd,
	   off_t offset)
{
	unsigned int nflags = 0;
	void *ret;

	if (!length) {
		errno = EINVAL;
		return MAP_FAILED;
	}
	if (flags & MAP_ANONYMOUS) {
		nflags |= IRONOS_MAP_ANONYMOUS;
		if (flags & MAP_PRIVATE)
			nflags |= IRONOS_MAP_PRIVATE;
		if (flags & MAP_FIXED)
			nflags |= IRONOS_MAP_FIXED;
		if (addr && !(flags & MAP_FIXED)) {
			errno = EINVAL;
			return MAP_FAILED;
		}
		ret = ironos_mmap(addr, length, prot, (int)nflags);
		if (!ret) {
			errno = ENOMEM;
			return MAP_FAILED;
		}
		return ret;
	}
	if (fd < 0 || offset != 0 || (flags & MAP_FIXED)) {
		errno = EINVAL;
		return MAP_FAILED;
	}
	ret = ironos_mmap_file(fd, length, prot);
	if (!ret) {
		errno = ENOMEM;
		return MAP_FAILED;
	}
	return ret;
}

int munmap(void *addr, size_t length)
{
	return (int)posix_ret(ironos_munmap(addr, length));
}

int mprotect(void *addr, size_t length, int prot)
{
	return (int)posix_ret(ironos_mprotect(addr, length, prot));
}

int madvise(void *addr, size_t length, int advice)
{
	return (int)posix_ret(ironos_madvise(addr, length, advice));
}
