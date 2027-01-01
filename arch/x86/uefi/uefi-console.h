/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_UEFI_CONSOLE_H
#define _IRONOS_UEFI_CONSOLE_H

#include <kernel/types.h>

#define FONT_W	8
#define FONT_H	16

extern u32 *fb_ptr;
extern u32 fb_width;
extern u32 fb_height;
extern u32 fb_stride;
extern u32 fb_fmt;
extern u32 *fb2_ptr;
extern u32 fb2_width;
extern u32 fb2_height;
extern u32 fb2_stride;
extern u32 fb2_fmt;
extern u32 fg_rgb;
extern u32 bg_rgb;
extern u32 cur_col;
extern u32 cur_row;
extern u32 cols;
extern u32 rows;

void serial_init(void);
void serial_putc(char c);
void serial_puts(const char *s);
void serial_hex(u64 v);
void fb_clear(u32 rgb);
void fb_putc(char ch);
void fb_puts(const char *s);
void fb_console_clear(void);
void fb_splash_show(int percent, const char *label);
void fb_splash_error(const char *msg);
int fb_splash_is_active(void);

#endif /* _IRONOS_UEFI_CONSOLE_H */
