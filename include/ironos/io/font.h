/* SPDX-License-Identifier: GPL-2.0 */
/*
 * TrueType service. Embedded subsets, 8-bit alpha masks, per-size cache,
 * integer metrics. A GB2312 subset backs CJK.
 */
#ifndef _IRONOS_FONT_H
#define _IRONOS_FONT_H

#ifdef __cplusplus
extern "C" {
#endif

#include <ironos/io/types.h>

enum font_role {
	FONT_ROLE_UI = 0,
	FONT_ROLE_UI_BOLD,
	FONT_ROLE_MONO,
	FONT_ROLE_COUNT
};

/* Fluent 2 type ramp, expressed in logical (100% DPI) pixels. */
#define FONT_PX_CAPTION		12
#define FONT_PX_BODY		14
#define FONT_PX_TITLE		16
#define FONT_PX_SUBTITLE	20
#define FONT_PX_DISPLAY		28
#define FONT_PX_CLOCK		42

int font_init(void);
void font_set_scale(int scale);
void font_prewarm(int role, int logical_px, const char *chars);
int font_ready(void);
int font_ui_scale(void);

int font_px(int logical_px);
int font_line_height(int logical_px);
int font_ascent(int logical_px);
int font_text_width(int role, const char *s, int logical_px);

/*
 * Draw a UTF-8 string.  ASCII comes from the UI/mono faces; other code
 * points fall back to the embedded Noto Sans SC CJK face.  y is the top of
 * the line box; glyphs are positioned on the face baseline internally.
 * When opaque is non-zero the advance box is cleared to bg first, matching
 * the historical 8x16 API.
 */
void font_draw_text(int x, int y, const char *s, u32 fg, u32 bg,
		    int logical_px, int role, int opaque);

/* Internal parser/rasteriser entry points, split across font-ttf.c and font-raster.c. */
struct ttf_face;
struct font_glyph {
	int w;
	int h;
	int left;
	int top;
	int advance;
	u8 *bitmap;
};

struct ttf_face *font_ttf_open(const u8 *data, u32 length);
int font_ttf_metrics(const struct ttf_face *face, int px, int *ascent,
		     int *descent, int *line_height);
int font_ttf_glyph(struct ttf_face *face, unsigned int codepoint, int px,
		   struct font_glyph *glyph);
int font_ttf_glyph_index(const struct ttf_face *face, unsigned int codepoint);
int font_ttf_units(const struct ttf_face *face);

#ifdef __cplusplus
}
#endif

#endif /* _IRONOS_FONT_H */
