/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_IO_PRINT_H
#define _IRONOS_IO_PRINT_H

#ifdef __cplusplus
extern "C" {
#endif

#include <ironos/io/compiler.h>
#include <ironos/io/types.h>

int io_print(const char *fmt, ...) __printf(1, 2);
int printf(const char *fmt, ...) __printf(1, 2);
int snprintf(char *buf, size_t size, const char *fmt, ...) __printf(3, 4);
int vsnprintf(char *buf, size_t size, const char *fmt, va_list args);
void io_panic(const char *fmt, ...) __printf(1, 2) __noreturn;

#ifdef __cplusplus
}
#endif

#endif /* _IRONOS_IO_PRINT_H */
