/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _POSIX_STRINGS_H
#define _POSIX_STRINGS_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stddef.h>

int strcasecmp(const char *a, const char *b);
int strncasecmp(const char *a, const char *b, size_t n);
void bzero(void *mem, size_t n);
void explicit_bzero(void *mem, size_t n);

#ifdef __cplusplus
}
#endif

#endif
