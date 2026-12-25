/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _POSIX_ASSERT_H
#define _POSIX_ASSERT_H

#ifdef __cplusplus
extern "C" {
#endif

void __assert_fail(const char *expr, const char *file, int line)
	__attribute__((noreturn));
#ifdef NDEBUG
#define assert(expr) ((void)0)
#else
#define assert(expr) ((expr) ? (void)0 : __assert_fail(#expr, __FILE__, __LINE__))
#endif

#ifdef __cplusplus
}
#endif

#endif
