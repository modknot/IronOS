/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_GUI_H
#define _IRONOS_GUI_H

#include <kernel/types.h>

void gui_init(void);
void gui_run(void);
void gui_launch_app(int app);
void gui_mark_dirty(void);
void gui_mouse_event(s8 dx, s8 dy, u8 buttons);
int gui_mouse_ready(void);
int gui_settings_load(void);
int gui_settings_save(void);
int gui_settings_reset(void);
const char *gui_settings_status(void);

#endif /* _IRONOS_GUI_H */
