/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_CONSOLE_H
#define _IRONOS_CONSOLE_H

#include <kernel/types.h>

void console_init(void);
void console_write(const char *s, size_t len);
void console_clear(void);
void console_register_fb(void (*putc_fn)(char), void (*clear_fn)(void));
void console_detach_fb(void);
void console_register_panic(void (*fn)(const char *));
void console_panic_screen(const char *msg);
void console_register_dirty(void (*fn)(void));
void console_disable_vga(void);

int console_vt_count(void);
const char *console_vt_line(int index);

u32 console_generation_get(void);

#endif /* _IRONOS_CONSOLE_H */
