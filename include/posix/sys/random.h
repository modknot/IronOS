/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _POSIX_SYS_RANDOM_H
#define _POSIX_SYS_RANDOM_H

#ifdef __cplusplus
extern "C" {
#endif

#include <sys/types.h>

#define GRND_NONBLOCK 1
#define GRND_RANDOM 2
#define GRND_INSECURE 4

ssize_t getrandom(void *buf, size_t buflen, unsigned int flags);
int getentropy(void *buf, size_t len);

#ifdef __cplusplus
}
#endif

#endif
