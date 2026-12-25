/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_GFX_H
#define _IRONOS_GFX_H

#ifdef __cplusplus
extern "C" {
#endif

#include <ironos/io/types.h>

#define GFX_RGB(r, g, b) (((u32)(r) << 16) | ((u32)(g) << 8) | (u32)(b))
#define GFX_BLACK   0x000000
#define GFX_WHITE   0xffffff
#define GFX_DIM     0x4a5568

int gfx_init(u64 fb_base, u32 width, u32 height, u32 stride, u32 format);
int gfx_ready(void);
int gfx_backed(void);
int gfx_ui_scale(void);
void gfx_set_ui_scale(int percent);
u64 gfx_front_base(void);
u32 gfx_width(void);
u32 gfx_height(void);

void gfx_clear(u32 rgb);
void gfx_set_clip(int x, int y, int w, int h);
void gfx_set_clip_bounds(int x0, int y0, int x1, int y1);
void gfx_clip_bounds(int *x0, int *y0, int *x1, int *y1);
void gfx_reset_clip(void);
u32 *gfx_back_buffer(void);

void gfx_pixel(int x, int y, u32 rgb);
void gfx_blend_pixel(int x, int y, u32 rgb, u8 alpha);
void gfx_fill(int x, int y, int w, int h, u32 rgb);
void gfx_blend_fill(int x, int y, int w, int h, u32 rgb, u8 alpha);
void gfx_rect(int x, int y, int w, int h, u32 rgb);
void gfx_hline(int x, int y, int w, u32 rgb);
void gfx_vline(int x, int y, int h, u32 rgb);
void gfx_blit(int x, int y, int w, int h, const u32 *src, int stride);
void gfx_blit_fast(int x, int y, int w, int h, const u32 *src, int stride);
void gfx_blit_scaled(int x, int y, int w, int h, const u32 *src, int sw, int sh);

/*
 * Frosted-glass backdrop.  gfx_blur_area_round() leaves the pixels outside
 * the rounded silhouette untouched, so a menu can blur only the area it
 * actually covers instead of leaving a rectangular halo.
 */
void gfx_blur_area(int x, int y, int w, int h, int radius);
void gfx_blur_area_round(int x, int y, int w, int h, int radius, int corner);


void gfx_char(int x, int y, char c, u32 fg, u32 bg);
void gfx_char_scaled(int x, int y, int scale, char c, u32 fg, u32 bg);
void gfx_char_transparent(int x, int y, char c, u32 fg);
void gfx_char_scaled_transparent(int x, int y, int scale, char c, u32 fg);
void gfx_text(int x, int y, const char *s, u32 fg, u32 bg);
void gfx_text_transparent(int x, int y, const char *s, u32 fg);
int gfx_text_width(const char *s);

/* TTF-backed variants.  Sizes use the 100% logical type ramp. */
void gfx_text_size(int x, int y, const char *s, u32 fg, u32 bg, int size);
void gfx_text_size_transparent(int x, int y, const char *s, u32 fg, int size);
void gfx_text_bold_size_transparent(int x, int y, const char *s, u32 fg,
				    int size);
int gfx_text_width_size(const char *s, int size);
void gfx_text_mono(int x, int y, const char *s, u32 fg, u32 bg);
void gfx_text_mono_transparent(int x, int y, const char *s, u32 fg);
int gfx_text_width_mono(const char *s);

void gfx_present(void);
void gfx_present_rect(int x, int y, int w, int h);

#ifdef __cplusplus
}
#endif

#endif /* _IRONOS_GFX_H */
