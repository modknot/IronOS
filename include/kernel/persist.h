/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_PERSIST_H
#define _IRONOS_PERSIST_H

#include <kernel/types.h>

#define PERSIST_SETTINGS_PATH	"/disk/SETTINGS.CFG"
#define PERSIST_SETTINGS_BYTES	4096
#define PERSIST_LOG_PATH	"/disk/IRONLOG.BIN"
#define PERSIST_LOG_BYTES	8192
#define PERSIST_USER_PATH	"/disk/USERDATA.TXT"
#define PERSIST_BOOT_PATH	"/disk/BOOTOK.BIN"
#define PERSIST_REQUEST_PATH	"/disk/BOOTREQ.CFG"
#define PERSIST_CRASH_PATH	"/disk/CRASH.TXT"

struct iron_settings {
	u8 language_zh;
	u8 theme_dark;
	u8 clock_24h;
	u8 wallpaper_aurora;
	u8 accent;
	u8 animations;
	u8 scale;
	u8 reserved[9];
};

int persist_settings_load(struct iron_settings *out);
int persist_settings_save(const struct iron_settings *in);
int persist_settings_erase(void);

int persist_log_init(void);
int persist_log_write(const char *fmt, ...);
int persist_log_lines(char *buf, u32 max);

int persist_user_write(const char *text);
int persist_user_read(char *buf, u32 max);

int persist_boot_mark(void);
int persist_boot_info(char *buf, u32 max);
u32 persist_boot_request(char *slot);

int persist_crash_write(const char *msg);
int persist_crash_read(char *buf, u32 max);
int persist_crash_clear(void);

#endif /* _IRONOS_PERSIST_H */
