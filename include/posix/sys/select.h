/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _POSIX_SYS_SELECT_H
#define _POSIX_SYS_SELECT_H

#ifdef __cplusplus
extern "C" {
#endif

#include <time.h>
#include <sys/time.h>

#define FD_SETSIZE 64

typedef struct {
	unsigned long bits[1];
} fd_set;

#define FD_ZERO(set) ((set)->bits[0] = 0)
#define FD_SET(fd, set) \
	((fd) >= 0 && (fd) < FD_SETSIZE ? ((set)->bits[0] |= 1UL << (fd)) : 0)
#define FD_CLR(fd, set) \
	((fd) >= 0 && (fd) < FD_SETSIZE ? ((set)->bits[0] &= ~(1UL << (fd))) : 0)
#define FD_ISSET(fd, set) \
	((fd) >= 0 && (fd) < FD_SETSIZE && ((set)->bits[0] & (1UL << (fd))))

int select(int nfds, fd_set *readfds, fd_set *writefds, fd_set *exceptfds,
	   struct timeval *timeout);

#ifdef __cplusplus
}
#endif

#endif
