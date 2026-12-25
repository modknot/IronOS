/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_IO_STRING_H
#define _IRONOS_IO_STRING_H

#ifdef __cplusplus
extern "C" {
#endif

#include <ironos/io/types.h>

void *memcpy(void *dest, const void *src, size_t count);
void *memmove(void *dest, const void *src, size_t count);
void *memset(void *dest, int c, size_t count);
int memcmp(const void *a, const void *b, size_t count);
size_t strlen(const char *s);
size_t strnlen(const char *s, size_t maxlen);
char *strcpy(char *dest, const char *src);
char *strncpy(char *dest, const char *src, size_t count);
int strcmp(const char *a, const char *b);
int strncmp(const char *a, const char *b, size_t count);
char *strchr(const char *s, int c);
char *strrchr(const char *s, int c);
char *strstr(const char *haystack, const char *needle);
char *strcat(char *dest, const char *src);
char *strncat(char *dest, const char *src, size_t count);
char *strdup(const char *s);

#ifdef __cplusplus
}
#endif

#endif /* _IRONOS_IO_STRING_H */
