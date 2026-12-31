/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_IO_DISPLAY_H
#define _IRONOS_IO_DISPLAY_H

#ifdef __cplusplus
extern "C" {
#endif

#include <ironos/io/types.h>

#define IO_INPUT_MOUSE 0
#define IO_INPUT_KEY 1

struct io_display {
	u32 width;
	u32 height;
	u32 stride;
	u32 format;
	u32 scale;
	u32 pages;
	u64 phys;
	u32 pixel_size;
	u32 reserved;
	u32 monitors;
	u32 offset2;
	u32 width2;
	u32 height2;
	u32 stride2;
	u32 format2;
	u64 phys2;
	u32 pages2;
	u32 reserved2;
};

struct io_input_event {
	u32 type;
	s32 a;
	s32 b;
	s32 c;
};

long io_display_info(struct io_display *out);
void *io_display_map(void);
void gfx_init_second(void *fb2, u32 w2, u32 h2, u32 stride2, u32 format2,
		     int virtual_extend);
long io_input_poll(struct io_input_event *events, size_t max);
long io_input_wait(struct io_input_event *events, size_t max,
		   unsigned int wait_ms);
long io_input_inject(const struct io_input_event *ev);

#ifdef __cplusplus
}
#endif

#endif /* _IRONOS_IO_DISPLAY_H */
