/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_PRINTK_H
#define _IRONOS_PRINTK_H

#include <kernel/compiler.h>
#include <kernel/types.h>

#define KERN_EMERG   "<0>"
#define KERN_ALERT   "<1>"
#define KERN_CRIT    "<2>"
#define KERN_ERR     "<3>"
#define KERN_WARNING "<4>"
#define KERN_NOTICE  "<5>"
#define KERN_INFO    "<6>"
#define KERN_DEBUG   "<7>"

int printk(const char *fmt, ...) __printf(1, 2);
int snprintf(char *buf, size_t size, const char *fmt, ...) __printf(3, 4);
int vsnprintf(char *buf, size_t size, const char *fmt, va_list args);

void panic(const char *fmt, ...) __printf(1, 2) __noreturn;

#endif /* _IRONOS_PRINTK_H */
