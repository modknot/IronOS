/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Back buffer at native scanout size; gfx_present() copies rows. With no
 * contiguous buffer available, drawing goes to the visible framebuffer.
 */

#include <ironos/io/io.h>
#include <ironos/io/gfx.h>
#include <ironos/io/font.h>
#include <ironos/io/print.h>
#include <ironos/io/memory.h>
#include <ironos/io/string.h>

#include <ironos/io/font8x16.h>

static u32 *front;
static u32 *front2;
static u32 *volatile back;
static u32 mon1_w;
static u32 mon1_h;
static u32 mon1_stride;
static u32 mon2_w;
static u32 mon2_h;
static u32 mon2_stride;
static u32 fb_w;
static u32 fb_h;
static u32 fb_stride;
static u32 fb_fmt;
static u32 out_w;
static u32 out_h;
static int ui_scale = 100;
static int ready;

static int clip_x0;
static int clip_y0;
static int clip_x1;
static int clip_y1;

static u32 pack(u32 rgb)
{
	/*
	 * Direct framebuffer writes bypass the firmware's Blt conversion, and
	 * QEMU's stdvga scanout is 32-bit RGBX regardless of the PixelFormat
	 * advertised by GOP, so pixels are stored as 0x00RRGGBB here.
	 */
	return (rgb & 0xffffff);
}

#define GFX_BLUR_MAX_W	4096
#define GFX_BLUR_MAX_H	2160

static u32 blur_line[GFX_BLUR_MAX_W];
static u32 blur_out[GFX_BLUR_MAX_W];

int gfx_init(u64 fb_base, u32 width, u32 height, u32 stride, u32 format)
{
	u64 bytes;
	u32 pages;
	u64 back_phys;

	(void)fb_base;
	front = (u32 *)io_display_map();
	if (!front)
		return -1;
	out_w = width;
	out_h = height;
	mon1_w = width;
	mon1_h = height;
	mon1_stride = stride ? stride : width;
	fb_stride = stride ? stride : width;
	fb_fmt = format;
	ui_scale = 100;

	/*
	 * Fluent DPI tier.  The compositor now paints a native-resolution
	 * back buffer and accumulates the scale step into typography, metrics
	 * and every window geometry.  There is no whole-canvas resample.
	 */
	if (width >= 1600 && height >= 900)
		ui_scale = 125;

	fb_w = width;
	fb_h = height;

	bytes = (u64)fb_w * fb_h * 4;
	pages = (u32)((bytes + IO_PAGE_SIZE - 1) >> IO_PAGE_SHIFT);
	back_phys = io_pages_alloc(pages);

	if (back_phys) {
		back = (u32 *)(uintptr_t)back_phys;
		io_print("gfx: back=%p front=%p pages=%u\n", back, front,
		       (unsigned int)pages);
	} else {
		/* No back buffer: draw straight to scanout at the 100% tier. */
		ui_scale = 100;
		back = front;
	}

	clip_x0 = 0;
	clip_y0 = 0;
	clip_x1 = (int)fb_w;
	clip_y1 = (int)fb_h;
	ready = 1;

	font_init();
	font_set_scale(ui_scale);
	font_prewarm(FONT_ROLE_UI, FONT_PX_CLOCK, "0123456789:");
	font_prewarm(FONT_ROLE_MONO, FONT_PX_BODY,
		     " !\"#$%&'()*+,-./0123456789:;<=>?@"
		     "ABCDEFGHIJKLMNOPQRSTUVWXYZ[\\]^_`"
		     "abcdefghijklmnopqrstuvwxyz{|}~");

	return 0;
}

void gfx_init_second(void *fb2, u32 w2, u32 h2, u32 stride2, u32 format2,
		     int virtual_extend)
{
	u32 new_w;
	u32 new_h;
	u64 bytes;
	u32 pages;
	u64 back_phys;

	(void)format2;
	if (!fb2 || !w2 || !h2 || mon2_w)
		return;
	front2 = (u32 *)fb2;
	mon2_w = w2;
	mon2_h = h2;
	mon2_stride = stride2 ? stride2 : w2;
	new_w = virtual_extend ? mon1_w + w2 : mon1_w;
	new_h = h2 > mon1_h ? h2 : mon1_h;
	bytes = (u64)new_w * new_h * 4;
	pages = (u32)((bytes + IO_PAGE_SIZE - 1) >> IO_PAGE_SHIFT);
	back_phys = io_pages_alloc(pages);
	if (!back_phys) {
		front2 = 0;
		mon2_w = 0;
		mon2_h = 0;
		return;
	}
	back = (u32 *)(uintptr_t)back_phys;
	fb_w = new_w;
	fb_h = new_h;
	out_w = fb_w;
	out_h = fb_h;
	clip_x0 = 0;
	clip_y0 = 0;
	clip_x1 = (int)fb_w;
	clip_y1 = (int)fb_h;
	io_print("gfx: second display %ux%u, desktop %ux%u\n", w2, h2,
	       fb_w, fb_h);
}

int gfx_ui_scale(void)
{
	return ui_scale;
}

void gfx_set_ui_scale(int percent)
{
	if (percent < 100)
		percent = 100;
	if (percent > 125)
		percent = 125;
	ui_scale = percent;
}

int gfx_ready(void)
{
	return ready;
}

int gfx_backed(void)
{
	return back != front;
}

u64 gfx_front_base(void)
{
	return (u64)(uintptr_t)front;
}

u32 gfx_width(void)
{
	return fb_w;
}

u32 gfx_height(void)
{
	return fb_h;
}

void gfx_clear(u32 rgb)
{
	u32 c = pack(rgb);
	u64 n = (u64)fb_w * fb_h;
	u64 i;

	if (!ready)
		return;

	for (i = 0; i < n; i++)
		back[i] = c;
}

void gfx_set_clip(int x, int y, int w, int h)
{
	clip_x0 = x;
	clip_y0 = y;
	clip_x1 = x + w;
	clip_y1 = y + h;
}

void gfx_set_clip_bounds(int x0, int y0, int x1, int y1)
{
	clip_x0 = x0;
	clip_y0 = y0;
	clip_x1 = x1;
	clip_y1 = y1;
}

void gfx_clip_bounds(int *x0, int *y0, int *x1, int *y1)
{
	if (x0)
		*x0 = clip_x0;
	if (y0)
		*y0 = clip_y0;
	if (x1)
		*x1 = clip_x1;
	if (y1)
		*y1 = clip_y1;
}

u32 *gfx_back_buffer(void)
{
	return back;
}

void gfx_reset_clip(void)
{
	clip_x0 = 0;
	clip_y0 = 0;
	clip_x1 = (int)fb_w;
	clip_y1 = (int)fb_h;
}

void gfx_pixel(int x, int y, u32 rgb)
{
	if (!ready)
		return;
	if (x < clip_x0 || x >= clip_x1 || y < clip_y0 || y >= clip_y1)
		return;
	back[(u64)y * fb_w + x] = pack(rgb);
}

void gfx_blend_pixel(int x, int y, u32 rgb, u8 alpha)
{
	u32 dst, r, g, b;
	u32 sr, sg, sb;

	if (!ready || alpha == 0)
		return;
	if (x < clip_x0 || x >= clip_x1 || y < clip_y0 || y >= clip_y1)
		return;
	if (alpha == 255) {
		back[(u64)y * fb_w + x] = pack(rgb);
		return;
	}

	dst = back[(u64)y * fb_w + x];
	r = (dst >> 16) & 0xff;
	g = (dst >> 8) & 0xff;
	b = dst & 0xff;
	sr = (rgb >> 16) & 0xff;
	sg = (rgb >> 8) & 0xff;
	sb = rgb & 0xff;

	r = (sr * alpha + r * (255 - alpha)) / 255;
	g = (sg * alpha + g * (255 - alpha)) / 255;
	b = (sb * alpha + b * (255 - alpha)) / 255;
	back[(u64)y * fb_w + x] = (r << 16) | (g << 8) | b;
}

void gfx_blend_fill(int x, int y, int w, int h, u32 rgb, u8 alpha)
{
	int yy;
	int x0 = x < clip_x0 ? clip_x0 : x;
	int y0 = y < clip_y0 ? clip_y0 : y;
	int x1 = x + w > clip_x1 ? clip_x1 : x + w;
	int y1 = y + h > clip_y1 ? clip_y1 : y + h;

	if (!ready || alpha == 0 || x1 <= x0 || y1 <= y0)
		return;
	if (alpha == 255) {
		gfx_fill(x, y, w, h, rgb);
		return;
	}

	for (yy = y0; yy < y1; yy++) {
		for (int xx = x0; xx < x1; xx++)
			gfx_blend_pixel(xx, yy, rgb, alpha);
	}
}

void gfx_fill(int x, int y, int w, int h, u32 rgb)
{
	int yy;
	u32 c = pack(rgb);
	int x0 = x < clip_x0 ? clip_x0 : x;
	int y0 = y < clip_y0 ? clip_y0 : y;
	int x1 = x + w > clip_x1 ? clip_x1 : x + w;
	int y1 = y + h > clip_y1 ? clip_y1 : y + h;

	if (!ready || x1 <= x0 || y1 <= y0)
		return;

	for (yy = y0; yy < y1; yy++) {
		u32 *row = back + (u64)yy * fb_w;

		for (int xx = x0; xx < x1; xx++)
			row[xx] = c;
	}
}

void gfx_rect(int x, int y, int w, int h, u32 rgb)
{
	gfx_hline(x, y, w, rgb);
	gfx_hline(x, y + h - 1, w, rgb);
	gfx_vline(x, y, h, rgb);
	gfx_vline(x + w - 1, y, h, rgb);
}

void gfx_hline(int x, int y, int w, u32 rgb)
{
	gfx_fill(x, y, w, 1, rgb);
}

void gfx_vline(int x, int y, int h, u32 rgb)
{
	gfx_fill(x, y, 1, h, rgb);
}

void gfx_blit(int x, int y, int w, int h, const u32 *src, int stride)
{
	int yy;

	if (!ready || !src)
		return;

	for (yy = 0; yy < h; yy++) {
		int dy = y + yy;
		int x0 = x;
		int x1 = x + w;
		const u32 *row;
		u32 *dst;

		if (dy < clip_y0 || dy >= clip_y1)
			continue;
		if (x0 < clip_x0)
			x0 = clip_x0;
		if (x1 > clip_x1)
			x1 = clip_x1;
		if (x1 <= x0)
			continue;

		row = src + (u64)yy * stride;
		dst = back + (u64)dy * fb_w;

		for (int xx = x0; xx < x1; xx++)
			dst[xx] = pack(row[xx - x]);
	}
}

/* Source rows must already be 0x00RRGGBB, as produced by GFX_RGB. */
void gfx_blit_fast(int x, int y, int w, int h, const u32 *src, int stride)
{
	int yy;

	if (!ready || !src || w <= 0 || h <= 0)
		return;

	for (yy = 0; yy < h; yy++) {
		int dy = y + yy;
		int x0 = x;
		int x1 = x + w;

		if (dy < clip_y0 || dy >= clip_y1)
			continue;
		if (x0 < clip_x0)
			x0 = clip_x0;
		if (x1 > clip_x1)
			x1 = clip_x1;
		if (x1 <= x0)
			continue;

		memcpy(back + (u64)dy * fb_w + x0,
		       src + (u64)yy * stride + (x0 - x),
		       (u64)(x1 - x0) * sizeof(u32));
	}
}

void gfx_blit_scaled(int x, int y, int w, int h, const u32 *src, int sw, int sh)
{
	u64 sy_step;
	u64 sy_acc = 0;
	int yy;

	if (!ready || !src || sw <= 0 || sh <= 0 || w <= 0 || h <= 0 ||
	    sw > 4096 || sh > 4096)
		return;
	if ((u64)(uintptr_t)src > 0x100000000ULL)
		return;
	if (sw == w && sh == h) {
		gfx_blit(x, y, w, h, src, sw);
		return;
	}

	sy_step = ((u64)sh << 16) / (u64)h;
	for (yy = 0; yy < h; yy++) {
		int dy = y + yy;
		int sy = (int)(sy_acc >> 16);
		u64 sx_acc = 0;
		u64 sx_step = ((u64)sw << 16) / (u64)w;
		int xx;

		sy_acc += sy_step;
		if (sy >= sh)
			sy = sh - 1;

		if (dy < clip_y0 || dy >= clip_y1)
			continue;

		for (xx = 0; xx < w; xx++) {
			int dx = x + xx;
			int sx = (int)(sx_acc >> 16);

			sx_acc += sx_step;
			if (sx >= sw)
				sx = sw - 1;
			if (dx < clip_x0 || dx >= clip_x1)
				continue;
			back[(u64)dy * fb_w + dx] = pack(src[(u64)sy * sw + sx]);
		}
	}
}

void gfx_char(int x, int y, char c, u32 fg, u32 bg)
{
	const unsigned char *glyph;
	int yy, xx;

	if (!ready || c < 32 || c > 126)
		return;

	glyph = font8x16[(int)c - 32];

	for (yy = 0; yy < 16; yy++) {
		u8 bits = glyph[yy];

		for (xx = 0; xx < 8; xx++)
			gfx_pixel(x + xx, y + yy, (bits & (0x80 >> xx)) ? fg : bg);
	}
}

void gfx_char_scaled(int x, int y, int scale, char c, u32 fg, u32 bg)
{
	const unsigned char *glyph;
	int yy, xx, sy, sx;

	if (!ready || c < 32 || c > 126 || scale < 1)
		return;

	glyph = font8x16[(int)c - 32];

	for (yy = 0; yy < 16; yy++) {
		u8 bits = glyph[yy];

		for (xx = 0; xx < 8; xx++) {
			u32 color = (bits & (0x80 >> xx)) ? fg : bg;

			for (sy = 0; sy < scale; sy++)
				for (sx = 0; sx < scale; sx++)
					gfx_pixel(x + xx * scale + sx, y + yy * scale + sy,
						  color);
		}
	}
}

void gfx_text(int x, int y, const char *s, u32 fg, u32 bg)
{
	int cx = x;

	if (font_ready()) {
		font_draw_text(x, y, s, fg, bg, FONT_PX_BODY,
			       FONT_ROLE_UI, 1);
		return;
	}

	while (*s) {
		gfx_char(cx, y, *s, fg, bg);
		cx += 8;
		s++;
	}
}

void gfx_char_transparent(int x, int y, char c, u32 fg)
{
	const unsigned char *glyph;
	int yy, xx;

	if (!ready || c < 32 || c > 126)
		return;

	glyph = font8x16[(int)c - 32];

	for (yy = 0; yy < 16; yy++) {
		u8 bits = glyph[yy];

		for (xx = 0; xx < 8; xx++) {
			if (bits & (0x80 >> xx))
				gfx_pixel(x + xx, y + yy, fg);
		}
	}
}

void gfx_char_scaled_transparent(int x, int y, int scale, char c, u32 fg)
{
	const unsigned char *glyph;
	int yy, xx, sy, sx;

	if (!ready || c < 32 || c > 126 || scale < 1)
		return;

	glyph = font8x16[(int)c - 32];

	for (yy = 0; yy < 16; yy++) {
		u8 bits = glyph[yy];

		for (xx = 0; xx < 8; xx++) {
			if (!(bits & (0x80 >> xx)))
				continue;
			for (sy = 0; sy < scale; sy++)
				for (sx = 0; sx < scale; sx++)
					gfx_pixel(x + xx * scale + sx,
						  y + yy * scale + sy, fg);
		}
	}
}

void gfx_text_transparent(int x, int y, const char *s, u32 fg)
{
	int cx = x;

	if (font_ready()) {
		font_draw_text(x, y, s, fg, 0, FONT_PX_BODY,
			       FONT_ROLE_UI, 0);
		return;
	}

	while (*s) {
		gfx_char_transparent(cx, y, *s, fg);
		cx += 8;
		s++;
	}
}

int gfx_text_width(const char *s)
{
	if (font_ready())
		return font_text_width(FONT_ROLE_UI, s, FONT_PX_BODY);
	return (int)strlen(s) * 8;
}

void gfx_text_size(int x, int y, const char *s, u32 fg, u32 bg, int size)
{
	if (font_ready()) {
		font_draw_text(x, y, s, fg, bg, size, FONT_ROLE_UI, 1);
		return;
	}
	gfx_text(x, y, s, fg, bg);
}

void gfx_text_size_transparent(int x, int y, const char *s, u32 fg, int size)
{
	if (font_ready()) {
		font_draw_text(x, y, s, fg, 0, size, FONT_ROLE_UI, 0);
		return;
	}
	gfx_text_transparent(x, y, s, fg);
}

void gfx_text_bold_size_transparent(int x, int y, const char *s, u32 fg,
				    int size)
{
	if (font_ready()) {
		font_draw_text(x, y, s, fg, 0, size, FONT_ROLE_UI_BOLD, 0);
		return;
	}
	gfx_text_transparent(x, y, s, fg);
}

int gfx_text_width_size(const char *s, int size)
{
	if (font_ready())
		return font_text_width(FONT_ROLE_UI, s, size);
	return (int)strlen(s) * 8;
}

void gfx_text_mono(int x, int y, const char *s, u32 fg, u32 bg)
{
	if (font_ready()) {
		font_draw_text(x, y, s, fg, bg, FONT_PX_BODY,
			       FONT_ROLE_MONO, 1);
		return;
	}
	gfx_text(x, y, s, fg, bg);
}

void gfx_text_mono_transparent(int x, int y, const char *s, u32 fg)
{
	if (font_ready()) {
		font_draw_text(x, y, s, fg, 0, FONT_PX_BODY,
			       FONT_ROLE_MONO, 0);
		return;
	}
	gfx_text_transparent(x, y, s, fg);
}

int gfx_text_width_mono(const char *s)
{
	if (font_ready())
		return font_text_width(FONT_ROLE_MONO, s, FONT_PX_BODY);
	return (int)strlen(s) * 8;
}

static int blur_in_round(int px, int py, int w, int h, int r)
{
	int dx, dy;

	if (r <= 0)
		return 1;

	if (px < r && py < r) {
		dx = r - 1 - px;
		dy = r - 1 - py;
		return dx * dx + dy * dy <= r * r;
	}
	if (px >= w - r && py < r) {
		dx = px - (w - r);
		dy = r - 1 - py;
		return dx * dx + dy * dy <= r * r;
	}
	if (px < r && py >= h - r) {
		dx = r - 1 - px;
		dy = py - (h - r);
		return dx * dx + dy * dy <= r * r;
	}
	if (px >= w - r && py >= h - r) {
		dx = px - (w - r);
		dy = py - (h - r);
		return dx * dx + dy * dy <= r * r;
	}
	return 1;
}

/*
 * Separable box blur over the back buffer.  Two linear passes, edge
 * clamping, static line buffers so the compositor never allocates.
 */
static void blur_area_internal(int x, int y, int w, int h, int r, int corner)
{
	int xx, yy, i;
	int x0, y0, x1, y1;

	if (!ready || w <= 0 || h <= 0 || r <= 0)
		return;
	if ((u64)(uintptr_t)back > 0x100000000ULL ||
	    (u64)(uintptr_t)blur_line > 0x100000000ULL ||
	    (u64)(uintptr_t)blur_out > 0x100000000ULL) {
		return;
	}

	x0 = x < 0 ? 0 : x;
	y0 = y < 0 ? 0 : y;
	x1 = x + w > (int)fb_w ? (int)fb_w : x + w;
	y1 = y + h > (int)fb_h ? (int)fb_h : y + h;
	w = x1 - x0;
	h = y1 - y0;
	x = x0;
	y = y0;

	if (w <= 0 || h <= 0 || w > GFX_BLUR_MAX_W || h > GFX_BLUR_MAX_H)
		return;
	if (r >= w)
		r = w - 1;
	if (r >= h)
		r = h - 1;

	{
		static int dbg;
	
	}
	for (yy = 0; yy < h; yy++) {
		u32 sr = 0, sg = 0, sb = 0;
		int count = r * 2 + 1;

		for (i = 0; i < w; i++)
			blur_line[i] = back[(u64)(y + yy) * fb_w + x + i];

		for (i = -r; i <= r; i++) {
			int idx = i < 0 ? 0 : (i >= w ? w - 1 : i);
			u32 px = blur_line[idx];

			sr += (px >> 16) & 0xff;
			sg += (px >> 8) & 0xff;
			sb += px & 0xff;
		}

		for (i = 0; i < w; i++) {
			blur_out[i] = ((sr / count) << 16) |
				      ((sg / count) << 8) |
				      (sb / count);

			{
				int add = i + r + 1;
				int sub = i - r;
				u32 px;

				px = blur_line[add >= w ? w - 1 : add];
				sr += (px >> 16) & 0xff;
				sg += (px >> 8) & 0xff;
				sb += px & 0xff;

				px = blur_line[sub < 0 ? 0 : sub];
				sr -= (px >> 16) & 0xff;
				sg -= (px >> 8) & 0xff;
				sb -= px & 0xff;
			}
		}

		for (i = 0; i < w; i++) {
			if (blur_in_round(i, yy, w, h, corner))
				back[(u64)(y + yy) * fb_w + x + i] = blur_out[i];
		}
	}

	for (xx = 0; xx < w; xx++) {
		u32 sr = 0, sg = 0, sb = 0;
		int count = r * 2 + 1;

		for (i = 0; i < h; i++)
			blur_line[i] = back[(u64)(y + i) * fb_w + x + xx];

		for (i = -r; i <= r; i++) {
			int idx = i < 0 ? 0 : (i >= h ? h - 1 : i);
			u32 px = blur_line[idx];

			sr += (px >> 16) & 0xff;
			sg += (px >> 8) & 0xff;
			sb += px & 0xff;
		}

		for (i = 0; i < h; i++) {
			blur_out[i] = ((sr / count) << 16) |
				      ((sg / count) << 8) |
				      (sb / count);

			{
				int add = i + r + 1;
				int sub = i - r;
				u32 px;

				px = blur_line[add >= h ? h - 1 : add];
				sr += (px >> 16) & 0xff;
				sg += (px >> 8) & 0xff;
				sb += px & 0xff;

				px = blur_line[sub < 0 ? 0 : sub];
				sr -= (px >> 16) & 0xff;
				sg -= (px >> 8) & 0xff;
				sb -= px & 0xff;
			}
		}

		for (i = 0; i < h; i++) {
			if (blur_in_round(xx, i, w, h, corner))
				back[(u64)(y + i) * fb_w + x + xx] = blur_out[i];
		}
	}
}

void gfx_blur_area(int x, int y, int w, int h, int radius)
{
	(void)x; (void)y; (void)w; (void)h; (void)radius;
}

void gfx_blur_area_round(int x, int y, int w, int h, int radius, int corner)
{
	(void)x; (void)y; (void)w; (void)h; (void)radius; (void)corner;
}

void gfx_present(void)
{
	u32 y;
	u32 copy_w;

	if (!ready)
		return;
	if (back == front && !front2)
		return;

	copy_w = mon2_w && fb_w > mon1_w ? mon1_w : fb_w;
	for (y = 0; y < mon1_h && y < out_h; y++) {
		u64 dst = (u64)y * fb_stride;
		u64 src = (u64)y * fb_w;

		if (copy_w == mon1_w && fb_stride == mon1_w) {
			memcpy(front + dst, back + src,
			       (u64)copy_w * sizeof(u32));
		} else {
			memcpy(front + dst, back + src,
			       (u64)copy_w * sizeof(u32));
		}
	}
	if (front2 && mon2_w) {
		for (y = 0; y < mon2_h && y < out_h; y++) {
			u64 dst = (u64)y * mon2_stride;
			u64 src = (u64)y * fb_w + mon1_w;

			memcpy(front2 + dst, back + src,
			       (u64)mon2_w * sizeof(u32));
		}
	}
}

void gfx_present_rect(int x, int y, int w, int h)
{
	int x0 = x;
	int y0 = y;
	int x1 = x + w;
	int y1 = y + h;
	int yy;

	if (!ready)
		return;
	if (back == front && !front2)
		return;
	if (x0 < 0)
		x0 = 0;
	if (y0 < 0)
		y0 = 0;
	if (x1 > (int)fb_w)
		x1 = (int)fb_w;
	if (y1 > (int)fb_h)
		y1 = (int)fb_h;
	if (x1 <= x0 || y1 <= y0)
		return;
	/* Primary scanout covers [0, mon1_w). */
	if (x0 < (int)mon1_w) {
		int px1 = x1 < (int)mon1_w ? x1 : (int)mon1_w;
		int py1 = y1 < (int)mon1_h ? y1 : (int)mon1_h;

		for (yy = y0; yy < py1; yy++) {
			memcpy(front + (u64)yy * fb_stride + x0,
			       back + (u64)yy * fb_w + x0,
			       (u64)(px1 - x0) * sizeof(u32));
		}
	}
	/* Secondary scanout covers [mon1_w, mon1_w + mon2_w). */
	if (front2 && mon2_w && x1 > (int)mon1_w) {
		int sx0 = x0 > (int)mon1_w ? x0 : (int)mon1_w;
		int sx1 = x1 < (int)mon1_w + (int)mon2_w ? x1 :
			  (int)mon1_w + (int)mon2_w;
		int py1 = y1 < (int)mon2_h ? y1 : (int)mon2_h;

		for (yy = y0; yy < py1; yy++) {
			memcpy(front2 + (u64)yy * mon2_stride + (sx0 - mon1_w),
			       back + (u64)yy * fb_w + sx0,
			       (u64)(sx1 - sx0) * sizeof(u32));
		}
	}
}
