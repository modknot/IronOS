/* SPDX-License-Identifier: GPL-2.0 */

#include <ironos/io/fs.h>
#include <ironos/io/gfx.h>
#include <ironos/io/gui.h>
#include <ironos/io/memory.h>
#include <ironos/io/print.h>
#include <ironos/io/types.h>

#include "gui.h"

#define WALL_MAX_W 1920
#define WALL_MAX_H 1200

static u32 *wall_pixels;
static int wall_w;
static int wall_h;

static u32 *proc_pixels;
static int proc_w;
static int proc_h;
static u32 proc_pages;

static u32 get_le32(const u8 *p)
{
	return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) |
	       ((u32)p[3] << 24);
}

static u16 get_le16(const u8 *p)
{
	return (u16)((u16)p[0] | ((u16)p[1] << 8));
}

static int load_bmp(void)
{
	struct io_node *inode;
	u8 *stage;
	u8 *pixels;
	u32 file_size;
	u32 w, h, bpp, comp, off, stride;
	int bottom_up;
	u32 stage_pages;
	u32 out_pages;
	u32 y, x;

	inode = io_fs_lookup("/disk/WALL.BMP", io_fs_root());
	if (!inode || IO_IS_DIR(inode->mode)) {
		io_print("wallpaper: /disk/WALL.BMP not found, using procedural\n");
		return -1;
	}

	file_size = (u32)inode->size;
	if (file_size < 54) {
		io_print("wallpaper: file too small\n");
		return -1;
	}

	stage_pages = (file_size + IO_PAGE_SIZE - 1) >> IO_PAGE_SHIFT;
	stage = (u8 *)(uintptr_t)io_pages_alloc(stage_pages);
	if (!stage) {
		io_print("wallpaper: no memory for image\n");
		return -1;
	}

	if (io_fs_read_at(inode, stage, file_size, 0) != (ssize_t)file_size) {
		io_print("wallpaper: short read\n");
		io_pages_free((u64)(uintptr_t)stage, stage_pages);
		return -1;
	}

	if (stage[0] != 'B' || stage[1] != 'M') {
		io_print("wallpaper: not a BMP file\n");
		io_pages_free((u64)(uintptr_t)stage, stage_pages);
		return -1;
	}

	off = get_le32(stage + 10);
	w = get_le32(stage + 18);
	h = get_le32(stage + 22);
	bpp = get_le16(stage + 28);
	comp = get_le16(stage + 30);

	if (!w || !h || w > WALL_MAX_W) {
		io_print("wallpaper: unsupported size\n");
		io_pages_free((u64)(uintptr_t)stage, stage_pages);
		return -1;
	}

	bottom_up = (int)h > 0;
	if (!bottom_up)
		h = (u32)(-(int)h);
	if (h > WALL_MAX_H) {
		io_print("wallpaper: unsupported size\n");
		io_pages_free((u64)(uintptr_t)stage, stage_pages);
		return -1;
	}

	if (bpp != 24 || comp != 0) {
		io_print("wallpaper: need 24-bit uncompressed BMP\n");
		io_pages_free((u64)(uintptr_t)stage, stage_pages);
		return -1;
	}

	stride = (w * 3 + 3) & ~3u;
	if ((u64)off + (u64)stride * h > file_size) {
		io_print("wallpaper: truncated pixel data\n");
		io_pages_free((u64)(uintptr_t)stage, stage_pages);
		return -1;
	}

	out_pages = (w * h * 4 + IO_PAGE_SIZE - 1) >> IO_PAGE_SHIFT;
	wall_pixels = (u32 *)(uintptr_t)io_pages_alloc(out_pages);
	if (!wall_pixels) {
		io_print("wallpaper: no memory for decode buffer\n");
		io_pages_free((u64)(uintptr_t)stage, stage_pages);
		return -1;
	}

	pixels = stage + off;
	for (y = 0; y < h; y++) {
		u32 sy = bottom_up ? h - 1 - y : y;
		const u8 *row = pixels + (u64)sy * stride;
		u32 *dst = wall_pixels + (u64)y * w;

		for (x = 0; x < w; x++) {
			u8 b = row[x * 3 + 0];
			u8 g = row[x * 3 + 1];
			u8 r = row[x * 3 + 2];

			dst[x] = GFX_RGB(r, g, b);
		}
	}

	io_pages_free((u64)(uintptr_t)stage, stage_pages);

	wall_w = (int)w;
	wall_h = (int)h;

	io_print("wallpaper: %ux%u BMP loaded from /disk\n",
	       (unsigned int)w, (unsigned int)h);
	return 0;
}

static u32 lerp_color(u32 a, u32 b, int t, int total)
{
	int ar = (int)((a >> 16) & 0xff);
	int ag = (int)((a >> 8) & 0xff);
	int ab = (int)(a & 0xff);
	int br = (int)((b >> 16) & 0xff);
	int bg = (int)((b >> 8) & 0xff);
	int bb = (int)(b & 0xff);
	int r, g, bl;

	if (total <= 0)
		total = 1;
	r = ar + (br - ar) * t / total;
	g = ag + (bg - ag) * t / total;
	bl = ab + (bb - ab) * t / total;
	return GFX_RGB((u32)r, (u32)g, (u32)bl);
}

static void blend_buf(u32 *dst, u32 color, u8 alpha)
{
	u32 dr = (dst[0] >> 16) & 0xff;
	u32 dg = (dst[0] >> 8) & 0xff;
	u32 db = dst[0] & 0xff;
	u32 sr = (color >> 16) & 0xff;
	u32 sg = (color >> 8) & 0xff;
	u32 sb = color & 0xff;

	dr = (sr * alpha + dr * (255 - alpha)) / 255;
	dg = (sg * alpha + dg * (255 - alpha)) / 255;
	db = (sb * alpha + db * (255 - alpha)) / 255;
	*dst = GFX_RGB(dr, dg, db);
}

static void glow(u32 *buf, int w, int h, int cx, int cy, int radius,
		 u32 color, u8 max_alpha)
{
	int y0 = cy - radius;
	int y1 = cy + radius;
	int x0 = cx - radius;
	int x1 = cx + radius;
	int y;

	if (y0 < 0)
		y0 = 0;
	if (x0 < 0)
		x0 = 0;
	if (y1 >= h)
		y1 = h - 1;
	if (x1 >= w)
		x1 = w - 1;

	for (y = y0; y <= y1; y++) {
		int dy = y - cy;
		int x;

		for (x = x0; x <= x1; x++) {
			int dx = x - cx;
			int d2 = dx * dx + dy * dy;
			int r2 = radius * radius;
			u8 a;

			if (d2 >= r2)
				continue;
			/* Quadratic falloff: a soft orb, never a hard circle. */
			a = (u8)((u32)max_alpha * (u32)(r2 - d2) /
				 (u32)r2);
			blend_buf(buf + (u64)y * w + x, color, a);
		}
	}
}

static void bloom_petal(u32 *buf, int w, int h, int cx, int cy, int rx,
			int ry, int cosA, int sinA, u32 color, u8 max_alpha)
{
	int x0 = cx - (rx > ry ? rx : ry) - 2;
	int x1 = cx + (rx > ry ? rx : ry) + 2;
	int y0 = cy - (rx > ry ? rx : ry) - 2;
	int y1 = cy + (rx > ry ? rx : ry) + 2;

	if (x0 < 0) x0 = 0;
	if (y0 < 0) y0 = 0;
	if (x1 >= w) x1 = w - 1;
	if (y1 >= h) y1 = h - 1;
	if (rx <= 0 || ry <= 0)
		return;
	for (int y = y0; y <= y1; y++) {
		int dy = y - cy;

		for (int x = x0; x <= x1; x++) {
			int dx = x - cx;
			long xr = ((long)dx * cosA + (long)dy * sinA) >> 8;
			long yr = (-(long)dx * sinA + (long)dy * cosA) >> 8;
			long d = (xr * xr * 256) / ((long)rx * rx) +
				 (yr * yr * 256) / ((long)ry * ry);

			if (d >= 256)
				continue;
			/* Soft feathered edge: alpha falls smoothly to zero. */
			u8 a = (u8)((long)max_alpha * (256 - d) / 256);
			a = (u8)((long)a * (long)a / 255);
			blend_buf(buf + (u64)y * w + x, color, a);
		}
	}
}

static void render_bloom(u32 *buf, int w, int h, int dark)
{
	static const int a1c[7] = { 252, 136, -96, -250, -190, 36, 226 };
	static const int a1s[7] = { 44, 217, 237, 53, -171, -254, -120 };
	static const u32 col1[7] = {
		0x2a78e0, 0x2366cf, 0x345fd8, 0x2d55c8, 0x3c58d0,
		0x226ed8, 0x2e66d0
	};
	static const int a2c[7] = { 212, 27, -196, -246, -88, 150, 256 };
	static const int a2s[7] = { 143, 255, 165, -71, -241, -207, 9 };
	static const u32 col2[7] = {
		0x62ccff, 0x4db8ff, 0x7ad8ff, 0x55c2ff, 0x49b0ff,
		0x6ad2ff, 0x58c4ff
	};
	int fcx = w * 54 / 100;
	int fcy = h * 51 / 100;
	int rx = w * 30 / 100;
	int ry = w * 10 / 100;
	int off = w * 15 / 100;

	/* Deep cobalt backdrop glow behind the folded bloom. */
	for (int y = 0; y < h; y++) {
		u32 c = lerp_color(dark ? 0x061024 : 0x071126,
				   dark ? 0x0a224b : 0x0b2652, y, h - 1);

		for (int x = 0; x < w; x++)
			buf[(u64)y * w + x] = c;
	}
	glow(buf, w, h, fcx, fcy, w * 56 / 100, 0x1458b8, dark ? 115 : 105);
	glow(buf, w, h, fcx - w * 12 / 100, fcy + h * 8 / 100,
	     w * 42 / 100, 0x103b86, 78);
	/* Outer translucent ribbon petals. */
	for (int i = 0; i < 7; i++) {
		int cs = a1c[i], sn = a1s[i];
		int pcx = fcx + ((cs * off) >> 8);
		int pcy = fcy + ((sn * off) >> 8);

		bloom_petal(buf, w, h, pcx, pcy, rx, ry, cs, sn,
			    col1[i], 150);
	}
	/* Inner bright folds offset between the outer petals. */
	for (int i = 0; i < 7; i++) {
		int cs = a2c[i], sn = a2s[i];
		int off2 = w * 10 / 100;
		int pcx = fcx + ((cs * off2) >> 8);
		int pcy = fcy + ((sn * off2) >> 8);

		bloom_petal(buf, w, h, pcx, pcy, w * 21 / 100,
			    w * 55 / 1000, cs, sn, col2[i], 140);
	}
	/* Soft luminous core. */
	glow(buf, w, h, fcx - w * 3 / 100, fcy - h * 2 / 100,
	     w * 14 / 100, 0x9fe4ff, 120);
	glow(buf, w, h, fcx, fcy, w * 6 / 100, 0xffffff, 90);
}

void wallpaper_rebuild(void)
{
	int w = (int)gfx_width();
	int h = (int)gfx_height();
	int dark = gui_theme_is_dark();
	int aurora = gui_wallpaper_is_aurora();
	u32 top, bottom;
	int x, y;

	if (proc_pixels) {
		io_pages_free((u64)(uintptr_t)proc_pixels, proc_pages);
		proc_pixels = 0;
		proc_w = 0;
		proc_h = 0;
		proc_pages = 0;
	}
	if (w <= 0 || h <= 0)
		return;

	proc_pages = ((u32)w * (u32)h * 4 + IO_PAGE_SIZE - 1) >> IO_PAGE_SHIFT;
	proc_pixels = (u32 *)(uintptr_t)io_pages_alloc(proc_pages);
	if (!proc_pixels) {
		proc_pages = 0;
		return;
	}

	if (dark) {
		top = 0x101c30;
		bottom = 0x0a1322;
	} else {
		top = 0xf0f5fb;
		bottom = 0xdfe9f4;
	}

	for (y = 0; y < h; y++) {
		u32 c = lerp_color(top, bottom, y, h - 1);
		u32 *row = proc_pixels + (u64)y * w;

		for (x = 0; x < w; x++)
			row[x] = c;
	}

	if (aurora) {
		render_bloom(proc_pixels, w, h, dark);
	}

	proc_w = w;
	proc_h = h;
	io_print("wallpaper: procedural %ux%u %s/%s\n", (unsigned int)w,
	       (unsigned int)h, dark ? "dark" : "light",
	       aurora ? "aurora" : "solid");
}

int wallpaper_init(void)
{
	/* PE loaders are not required to zero .bss; do not trust stale pointers. */
	wall_pixels = 0;
	wall_w = 0;
	wall_h = 0;
	proc_pixels = 0;
	proc_w = 0;
	proc_h = 0;
	proc_pages = 0;

	if (load_bmp() == 0)
		return 0;
	wallpaper_rebuild();
	return proc_pixels ? 0 : -1;
}

void wallpaper_debug_state(void)
{
}

void wallpaper_draw(void)
{
	static int bad_reported;

	if (wall_pixels &&
	    ((u64)(uintptr_t)wall_pixels < IO_PAGE_SIZE ||
	     (u64)(uintptr_t)wall_pixels >= 0x0000800000000000ULL ||
	     wall_w <= 0 || wall_h <= 0 || wall_w > WALL_MAX_W ||
	     wall_h > WALL_MAX_H)) {
		if (!bad_reported) {
			io_print("wallpaper: bad wall ptr %lx w=%d h=%d\n",
			       (unsigned long)(uintptr_t)wall_pixels,
			       wall_w, wall_h);
			bad_reported = 1;
		}
		wall_pixels = 0;
	}
	if (wall_pixels) {
		if (wall_w == (int)gfx_width() && wall_h == (int)gfx_height())
			gfx_blit_fast(0, 0, wall_w, wall_h, wall_pixels, wall_w);
		else
			gfx_blit_scaled(0, 0, (int)gfx_width(), (int)gfx_height(),
					wall_pixels, wall_w, wall_h);
		return;
	}
	if (proc_pixels) {
		if ((u64)(uintptr_t)proc_pixels < IO_PAGE_SIZE ||
		    (u64)(uintptr_t)proc_pixels >= 0x0000800000000000ULL ||
		    proc_w <= 0 || proc_h <= 0 || proc_w > 4096 || proc_h > 4096) {
			if (!bad_reported) {
				io_print("wallpaper: bad proc ptr %lx w=%d h=%d\n",
				       (unsigned long)(uintptr_t)proc_pixels,
				       proc_w, proc_h);
				bad_reported = 1;
			}
			return;
		}
		if (proc_w == (int)gfx_width() && proc_h == (int)gfx_height())
			gfx_blit_fast(0, 0, proc_w, proc_h, proc_pixels, proc_w);
		else
			gfx_blit_scaled(0, 0, (int)gfx_width(), (int)gfx_height(),
					proc_pixels, proc_w, proc_h);
		return;
	}

	/* Last-resort two-row gradient, still smooth and never pixel art. */
	{
		int w = (int)gfx_width();
		int h = (int)gfx_height();
		u32 top = gui_theme_is_dark() ? 0x101c30 : 0xf0f5fb;
		u32 bottom = gui_theme_is_dark() ? 0x0a1322 : 0xdfe9f4;

		for (int y = 0; y < h; y += 2)
			gfx_fill(0, y, w, 2, lerp_color(top, bottom, y, h - 1));
	}
}
