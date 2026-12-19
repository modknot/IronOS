/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_HDA_H
#define _IRONOS_HDA_H

#include <kernel/types.h>

int hda_init(void);
int hda_ready(void);
int hda_beep(u32 ms);
int hda_play_file(const char *path);
int hda_set_volume(int percent);
int hda_volume(void);
void hda_print(void);

#endif /* _IRONOS_HDA_H */
