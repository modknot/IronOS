/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_ERRNO_H
#define _IRONOS_ERRNO_H

/*
 * Negative return values.  Zero is success; a positive return is a byte
 * count or a callback's own status, so callers test for < 0.
 */
#define EPERM		1
#define ENOENT		2
#define ESRCH		3
#define EINTR		4
#define EIO		5
#define E2BIG		7
#define ENOEXEC		8
#define EBADF		9
#define ECHILD		10
#define EAGAIN		11
#define ENOMEM		12
#define EACCES		13
#define EFAULT		14
#define EBUSY		16
#define EEXIST		17
#define EXDEV		18
#define ENODEV		19
#define ENOTDIR		20
#define EISDIR		21
#define EINVAL		22
#define EFBIG		27
#define ENOSPC		28
#define ESPIPE		29
#define EROFS		30
#define EPIPE		32
#define ENAMETOOLONG	36
#define ENOSYS		38
#define ENOTEMPTY	39
#define EMFILE		24
#define ENOTSUP		95
#define ETIMEDOUT	110
#define ECONNREFUSED	111

#ifndef EOPNOTSUPP
#define EOPNOTSUPP	95
#endif
#ifndef EAFNOSUPPORT
#define EAFNOSUPPORT	97
#endif
#ifndef EADDRINUSE
#define EADDRINUSE	98
#endif

const char *strerror(int err);

#endif /* _IRONOS_ERRNO_H */
#ifndef ENOTCONN
#define ENOTCONN	107
#endif
