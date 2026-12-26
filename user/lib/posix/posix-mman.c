/* SPDX-License-Identifier: GPL-2.0 */
#include "posix-internal.h"
#include <sys/mman.h>
#include <stdarg.h>
#include <string.h>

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
	if (fd < 0 || (flags & MAP_FIXED)) {
		errno = EINVAL;
		return MAP_FAILED;
	}
	if (offset < 0 || (offset & 4095)) {
		errno = EINVAL;
		return MAP_FAILED;
	}
	{
		long handle = 0;

		if (posix_fd_kind(fd, &handle) != POSIX_FD_FILE) {
			errno = EBADF;
			return MAP_FAILED;
		}
		ret = ironos_mmap_file_at(handle, length, prot,
					  (size_t)offset);
	}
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

void *mremap(void *old_address, size_t old_size, size_t new_size,
	     int flags, ...)
{
	void *target = 0;
	void *next;

	if (!old_address || (old_size & 4095) || (new_size & 4095)) {
		errno = EINVAL;
		return MAP_FAILED;
	}
	if (flags & MREMAP_FIXED) {
		va_list ap;

		if (!(flags & MREMAP_MAYMOVE) || !new_size) {
			errno = EINVAL;
			return MAP_FAILED;
		}
		va_start(ap, flags);
		target = va_arg(ap, void *);
		va_end(ap);
		if (!target || ((uintptr_t)target & 4095)) {
			errno = EINVAL;
			return MAP_FAILED;
		}
	}
	if (!new_size) {
		munmap(old_address, old_size);
		errno = EINVAL;
		return MAP_FAILED;
	}
	if (new_size <= old_size) {
		if (new_size < old_size)
			munmap((char *)old_address + new_size,
			       old_size - new_size);
		return old_address;
	}
	if (flags & MREMAP_FIXED) {
		if (munmap(target, new_size) < 0 && errno != EINVAL)
			return MAP_FAILED;
		next = mmap(target, new_size, PROT_READ | PROT_WRITE,
			    MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0);
	} else {
		next = mmap(0, new_size, PROT_READ | PROT_WRITE,
			    MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	}
	if (next == MAP_FAILED)
		return MAP_FAILED;
	if (old_size)
		memcpy(next, old_address, old_size);
	munmap(old_address, old_size);
	return next;
}
