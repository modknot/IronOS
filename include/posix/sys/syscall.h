/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _POSIX_SYS_SYSCALL_H
#define _POSIX_SYS_SYSCALL_H

#ifdef __cplusplus
extern "C" {
#endif

#include <ironos/syscall.h>

#define SYS_getpid IRONOS_SYS_GETPID
#define SYS_gettid IRONOS_SYS_GETTID
#define SYS_getrandom IRONOS_SYS_GETRANDOM
#define SYS_clock_gettime IRONOS_SYS_CLOCK_GETTIME
#define SYS_exit_group IRONOS_SYS_EXIT_GROUP

long syscall(long number, ...);

#ifdef __cplusplus
}
#endif

#endif
