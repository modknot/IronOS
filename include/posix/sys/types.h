/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _POSIX_SYS_TYPES_H
#define _POSIX_SYS_TYPES_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stddef.h>
#include <stdint.h>

typedef long ssize_t;
typedef int64_t off_t;
typedef int32_t pid_t;
typedef uint32_t uid_t;
typedef uint32_t gid_t;
typedef uint32_t mode_t;
typedef int64_t time_t;
typedef int64_t clock_t;
typedef int32_t suseconds_t;
typedef unsigned long ino_t;
typedef unsigned long dev_t;
typedef unsigned long nlink_t;
typedef long blksize_t;
typedef long blkcnt_t;

#ifdef __cplusplus
}
#endif

#endif
