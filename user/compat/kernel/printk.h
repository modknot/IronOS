/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_PRINTK_H
#define _IRONOS_PRINTK_H
#include <kernel/compiler.h>
#include <kernel/types.h>
#define KERN_EMERG ""
#define KERN_ALERT ""
#define KERN_CRIT ""
#define KERN_ERR ""
#define KERN_WARNING ""
#define KERN_NOTICE ""
#define KERN_INFO ""
#define KERN_DEBUG ""
int printk(const char *fmt, ...) __printf(1, 2);
int snprintf(char *buf, size_t size, const char *fmt, ...) __printf(3, 4);
int vsnprintf(char *buf, size_t size, const char *fmt, va_list args);
void panic(const char *fmt, ...) __printf(1, 2) __noreturn;
#endif
