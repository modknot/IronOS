/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_IO_CONSOLE_H
#define _IRONOS_IO_CONSOLE_H

#ifdef __cplusplus
extern "C" {
#endif

#include <ironos/io/types.h>

long io_write(const void *buffer, size_t length);
long io_console_read(void *buffer, size_t length);
long io_console_poll(void *buffer, size_t length);
long io_console_generation(void);
long io_tty_set_foreground(u32 pid);
long io_tty_set_login(const char *name);
long io_tty_feed(int c);
long io_tty_enable(int enable);
void io_console_write(const char *s, size_t len);
void io_console_clear(void);
void io_console_register_frame(void (*putc_fn)(char), void (*clear_fn)(void));
void io_console_register_dirty(void (*fn)(void));
void io_console_disable_vga(void);
int io_console_vt_count(void);
const char *io_console_vt_line(int index);

#ifdef __cplusplus
}
#endif

#endif /* _IRONOS_IO_CONSOLE_H */
