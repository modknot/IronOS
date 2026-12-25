/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_IO_AUDIO_H
#define _IRONOS_IO_AUDIO_H

#ifdef __cplusplus
extern "C" {
#endif

#include <ironos/io/types.h>

#define IO_HDA_INFO 1
#define IO_HDA_BEEP 2
#define IO_HDA_VOLUME 3
#define IO_HDA_SET_VOLUME 4

long io_hda_cmd(unsigned int op, unsigned int arg);
int hda_ready(void);
int hda_beep(u32 ms);
int hda_play_file(const char *path);
int hda_set_volume(int percent);
int hda_volume(void);
void hda_print(void);

#ifdef __cplusplus
}
#endif

#endif /* _IRONOS_IO_AUDIO_H */
