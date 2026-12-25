/* SPDX-License-Identifier: GPL-2.0 */
#include "posix-internal.h"
#include <sys/uio.h>
#include <unistd.h>

#define POSIX_IOV_MAX 1024

ssize_t readv(int fd, const struct iovec *iov, int iovcnt)
{
	ssize_t total = 0;
	int i;

	if (iovcnt < 0 || iovcnt > POSIX_IOV_MAX || (iovcnt && !iov)) {
		errno = EINVAL;
		return -1;
	}
	for (i = 0; i < iovcnt; i++) {
		size_t done = 0;

		while (done < iov[i].iov_len) {
			ssize_t n = read(fd, (char *)iov[i].iov_base + done,
					 iov[i].iov_len - done);

			if (n < 0)
				return total ? total : -1;
			if (n == 0)
				return total;
			done += (size_t)n;
			total += n;
		}
	}
	return total;
}

ssize_t writev(int fd, const struct iovec *iov, int iovcnt)
{
	ssize_t total = 0;
	int i;

	if (iovcnt < 0 || iovcnt > POSIX_IOV_MAX || (iovcnt && !iov)) {
		errno = EINVAL;
		return -1;
	}
	for (i = 0; i < iovcnt; i++) {
		size_t done = 0;

		while (done < iov[i].iov_len) {
			ssize_t n = write(fd, (const char *)iov[i].iov_base + done,
					  iov[i].iov_len - done);

			if (n < 0)
				return total ? total : -1;
			if (n == 0)
				return total;
			done += (size_t)n;
			total += n;
		}
	}
	return total;
}
