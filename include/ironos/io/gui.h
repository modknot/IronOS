/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_IO_GUI_H
#define _IRONOS_IO_GUI_H

#ifdef __cplusplus
extern "C" {
#endif

#include <ironos/io/types.h>

struct gui_perf_stats {
	u64 full_frames;
	u64 region_frames;
	u64 cursor_frames;
	u64 full_us_total;
	u64 region_us_total;
	u64 last_full_us;
	u64 last_region_us;
};

void gui_init(void);
void gui_run(void);
void gui_launch_app(int app);
void gui_mark_dirty(void);
void gui_mouse_event(s8 dx, s8 dy, u32 buttons);
int gui_mouse_ready(void);
void gui_perf_read(struct gui_perf_stats *out);
int gui_settings_load(void);
int gui_settings_save(void);
int gui_settings_reset(void);
const char *gui_settings_status(void);
int gui_lock_screen(void);
void gui_login_init(void);
int gui_is_locked(void);
int gui_login_needs_setup(void);
void gui_lock_set_locale_notice(const char *text);
void gui_detect_initial_locale(void);
int gui_lock_input(int c);
void gui_lock_paint(void);


#define IO_DESKTOP_CMD_PERF 1
#define IO_DESKTOP_CMD_LOCK 2
#define IO_DESKTOP_CMD_ACTIVE 3

long io_desktop_cmd(unsigned int cmd, const void *in, void *out,
		    size_t outlen);
long io_clipboard_set(const char *text);
long io_clipboard_get(char *buf, size_t cap);
long io_clipboard_clear(void);

#ifdef __cplusplus
}
#endif

#endif /* _IRONOS_IO_GUI_H */
