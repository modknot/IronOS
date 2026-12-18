/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_RT_H
#define _IRONOS_RT_H

#include <ironos/start.h>
#include <ironos/syscall.h>

void rt_putc(char c);
void rt_write(const char *buffer, size_t length);
void rt_puts(const char *text);
void rt_printf(const char *format, ...);
size_t rt_strlen(const char *text);
int rt_strcmp(const char *left, const char *right);
int rt_strncmp(const char *left, const char *right, size_t length);
char *rt_strcpy(char *dst, const char *src);
char *rt_strncpy(char *dst, const char *src, size_t length);
void *rt_memcpy(void *dst, const void *src, size_t length);
void *rt_memset(void *dst, int value, size_t length);
int rt_atoi(const char *text);
long rt_getline(char *buffer, size_t size);

int ironos_main(int argc, char **argv);

#endif /* _IRONOS_RT_H */