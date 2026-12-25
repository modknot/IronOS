/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _POSIX_SYS_EVENTFD_H
#define _POSIX_SYS_EVENTFD_H

#ifdef __cplusplus
extern "C" {
#endif

typedef unsigned long long eventfd_t;

#define EFD_SEMAPHORE 1
#define EFD_CLOEXEC 0x80000
#define EFD_NONBLOCK 0x800

int eventfd(unsigned int initval, int flags);

#ifdef __cplusplus
}
#endif

#endif
