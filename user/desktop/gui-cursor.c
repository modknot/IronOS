/* SPDX-License-Identifier: GPL-2.0 */

#include <ironos/io/gfx.h>
#include <ironos/io/types.h>

#include "gui.h"
#include "gui-cursor-mask.h"

void draw_cursor(void)
{
	int x = cursor_x;
	int y = cursor_y;
	int xx, yy;

	if (!cursor_visible)
		return;

	/* Soft drop shadow, derived from the same antialiased alpha mask. */
	for (yy = 0; yy < CURSOR_MASK_SIZE; yy++) {
		for (xx = 0; xx < CURSOR_MASK_SIZE; xx++) {
			u32 p = cursor_mask_rgba[yy * CURSOR_MASK_SIZE + xx];
			u8 a = (u8)(p >> 24);

			if (a)
				gfx_blend_pixel(x + xx + 2, y + yy + 2,
						0x000000, (u8)(a * 90 / 255));
		}
	}

	for (yy = 0; yy < CURSOR_MASK_SIZE; yy++) {
		for (xx = 0; xx < CURSOR_MASK_SIZE; xx++) {
			u32 p = cursor_mask_rgba[yy * CURSOR_MASK_SIZE + xx];
			u8 a = (u8)(p >> 24);

			if (a)
				gfx_blend_pixel(x + xx, y + yy,
						p & 0xffffff, a);
		}
	}
}
