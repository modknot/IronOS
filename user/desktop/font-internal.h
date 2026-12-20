/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_FONT_INTERNAL_H
#define _IRONOS_FONT_INTERNAL_H

#include <ironos/io/font.h>
#include <ironos/io/types.h>

#define TTF_MAX_CONTOURS	64
#define TTF_MAX_POINTS		768
#define TTF_MAX_EDGES		1536

struct ttf_point {
	int x;
	int y;
	u8 on_curve;
};

struct ttf_outline {
	int ncontours;
	u16 ends[TTF_MAX_CONTOURS];
	struct ttf_point points[TTF_MAX_POINTS];
	int npoints;
};

int font_rasterize(const struct ttf_face *face,
		   const struct ttf_outline *outline, int px,
		   struct font_glyph *glyph);

#endif /* _IRONOS_FONT_INTERNAL_H */
