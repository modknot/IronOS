/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Graphical image viewer for uncompressed BMP and binary PPM/PGM files
 * up to 64 KiB, decoded into a 320x240 RGB buffer and scaled to fit.
 */

#include <ironos/io/errno.h>
#include <ironos/io/fs.h>
#include <ironos/io/gfx.h>
#include <ironos/io/print.h>
#include <ironos/io/gui.h>
#include <ironos/io/string.h>
#include <ironos/io/types.h>

#include "gui.h"

#define VIEW_MAX_W 320
#define VIEW_MAX_H 240
#define VIEW_RAW_MAX (64 * 1024)

static u32 view_pixels[VIEW_MAX_W * VIEW_MAX_H];
static u8 view_raw[VIEW_RAW_MAX];
static int view_w;
static int view_h;
static int view_loaded;
static int view_zoom = 100;
static char view_msg[96] = "no image";
static char view_name[80] = "image";

static u32 rd32(const u8 *p)
{
	return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) |
	       ((u32)p[3] << 24);
}

static int parse_int(const char *s)
{
	int v = 0;

	while (*s >= '0' && *s <= '9')
		v = v * 10 + (*s++ - '0');
	return v;
}

static int pnm_token(const u8 *raw, size_t len, size_t *pos, char *tok, size_t max)
{
	size_t n = 0;

	while (*pos < len) {
		if (raw[*pos] == '#') {
			while (*pos < len && raw[*pos] != '\n')
				(*pos)++;
		} else if (raw[*pos] == ' ' || raw[*pos] == '\n' ||
			   raw[*pos] == '\r' || raw[*pos] == '\t') {
			(*pos)++;
		} else {
			break;
		}
	}
	if (*pos >= len)
		return -1;
	while (*pos < len && raw[*pos] != ' ' && raw[*pos] != '\n' &&
	       raw[*pos] != '\r' && raw[*pos] != '\t' && raw[*pos] != '#') {
		if (n + 1 < max)
			tok[n++] = (char)raw[*pos];
		(*pos)++;
	}
	tok[n] = 0;
	return n ? 0 : -1;
}

static int decode_ppm(const u8 *raw, size_t len)
{
	size_t pos = 2;
	char tok[16];
	int w, h, maxv;
	u32 n = 0;

	if (len < 10 || raw[0] != 'P' || raw[1] != '6')
		return -EINVAL;
	if (pnm_token(raw, len, &pos, tok, sizeof(tok)) < 0)
		return -EINVAL;
	w = parse_int(tok);
	if (pnm_token(raw, len, &pos, tok, sizeof(tok)) < 0)
		return -EINVAL;
	h = parse_int(tok);
	if (pnm_token(raw, len, &pos, tok, sizeof(tok)) < 0)
		return -EINVAL;
	maxv = parse_int(tok);
	if (w <= 0 || h <= 0 || w > VIEW_MAX_W || h > VIEW_MAX_H || maxv <= 0 ||
	    maxv > 255)
		return -EINVAL;
	pos++;
	if (pos + (size_t)w * (size_t)h * 3 > len)
		return -EINVAL;
	for (int y = 0; y < h; y++) {
		for (int x = 0; x < w; x++) {
			u32 r = raw[pos + n * 3];
			u32 g = raw[pos + n * 3 + 1];
			u32 b = raw[pos + n * 3 + 2];

			view_pixels[y * w + x] = (r << 16) | (g << 8) | b;
			n++;
		}
	}
	view_w = w;
	view_h = h;
	return 0;
}

static int decode_bmp(const u8 *raw, size_t len)
{
	u32 off, comp;
	int w, h, bpp;
	size_t stride;

	if (len < 54 || raw[0] != 'B' || raw[1] != 'M')
		return -EINVAL;
	off = rd32(raw + 10);
	w = (int)rd32(raw + 18);
	h = (int)rd32(raw + 22);
	bpp = (int)(raw[28] | (raw[29] << 8));
	comp = rd32(raw + 30);
	if (w <= 0 || h == 0 || w > VIEW_MAX_W || h < -VIEW_MAX_H ||
	    h > VIEW_MAX_H || (bpp != 24 && bpp != 32) || comp != 0)
		return -EINVAL;
	{
		int ah = h < 0 ? -h : h;
		size_t row;

		stride = (size_t)(((w * bpp + 31) / 32) * 4);
		if (off + stride * (size_t)ah > len)
			return -EINVAL;
		for (int y = 0; y < ah; y++) {
			int dy = h < 0 ? y : (ah - 1 - y);
			const u8 *src = raw + off + (size_t)y * stride;

			for (int x = 0; x < w; x++) {
				u32 b = src[x * (bpp / 8)];
				u32 g = src[x * (bpp / 8) + 1];
				u32 r = src[x * (bpp / 8) + 2];

				view_pixels[dy * w + x] = (r << 16) | (g << 8) | b;
			}
		}
		view_w = w;
		view_h = ah;
	}
	return 0;
}

int gui_viewer_open(struct io_node *file)
{
	ssize_t n;
	size_t len;
	int rc;

	view_loaded = 0;
	view_w = 0;
	view_h = 0;
	strcpy(view_name, "image");
	if (!file || !IO_IS_FILE(file->mode))
		return -EINVAL;
	len = (size_t)file->size;
	if (len > VIEW_RAW_MAX)
		len = VIEW_RAW_MAX;
	if (len < 8) {
		strcpy(view_msg, "file too small");
		return -EINVAL;
	}
	memset(view_raw, 0, sizeof(view_raw));
	n = io_fs_read_at(file, view_raw, len, 0);
	if (n <= 0) {
		strcpy(view_msg, "read failed");
		return n < 0 ? (int)n : -EIO;
	}
	rc = decode_bmp(view_raw, (size_t)n);
	if (rc < 0)
		rc = decode_ppm(view_raw, (size_t)n);
	if (rc < 0) {
		snprintf(view_msg, sizeof(view_msg),
			 "unsupported format (use 24/32-bit BMP or P6 PPM, <=%d KiB)",
			 VIEW_RAW_MAX / 1024);
		return rc;
	}
	view_loaded = 1;
	view_zoom = 100;
	snprintf(view_msg, sizeof(view_msg), "%dx%d RGB", view_w, view_h);
	return 0;
}

int gui_viewer_click(int x, int y)
{
	(void)x;
	(void)y;
	if (view_loaded) {
		view_zoom = 100;
		gui_mark_dirty();
	}
	return 0;
}

void gui_viewer_scroll(int delta)
{
	if (!view_loaded)
		return;
	view_zoom += delta * 25;
	if (view_zoom < 50)
		view_zoom = 50;
	if (view_zoom > 400)
		view_zoom = 400;
	gui_mark_dirty();
}

void paint_viewer(const struct window *w)
{
	int x = w->x + gui_scale_px(14);
	int top = w->y + TITLE_H + gui_scale_px(10);
	int area_w = w->w - gui_scale_px(28);
	int area_h = w->h - TITLE_H - gui_scale_px(48);

	gfx_fill(w->x + 1, w->y + TITLE_H, w->w - 2,
		 w->h - TITLE_H - 1, COL_BODY);
	gfx_text_size_transparent(x, top, view_name, COL_TEXT, FONT_PX_BODY);
	gfx_text_size_transparent(w->x + w->w - gui_scale_px(16) -
		      gfx_text_width_size(view_msg, FONT_PX_CAPTION),
		      top + gui_scale_px(2), view_msg, COL_MUTED, FONT_PX_CAPTION);
	top += gui_scale_px(28);
	gfx_fill(x, top, area_w, area_h, gui_theme_layer());
	if (view_loaded) {
		int dw = area_w;
		int dh = area_h;
		int sx;
		int sy;

		int ox0, oy0, ox1, oy1;

		if (view_w * dh > view_h * dw)
			dh = view_h * dw / view_w;
		else
			dw = view_w * dh / view_h;
		dw = dw * view_zoom / 100;
		dh = dh * view_zoom / 100;
		sx = x + (area_w - dw) / 2;
		sy = top + (area_h - dh) / 2;
		gfx_clip_bounds(&ox0, &oy0, &ox1, &oy1);
		gfx_set_clip_bounds(x, top, x + area_w, top + area_h);
		gfx_blit_scaled(sx, sy, dw, dh, view_pixels, view_w, view_h);
		gfx_set_clip_bounds(ox0, oy0, ox1, oy1);
	} else {
		const char *msg = gui_l("No image loaded. Open a BMP/PPM in Files.",
					"未加载图片。请在文件管理中打开 BMP/PPM。");

		gfx_text_size_transparent(x + (area_w - gfx_text_width_size(msg, FONT_PX_BODY)) / 2,
			      top + area_h / 2, msg, COL_MUTED, FONT_PX_BODY);
	}
}