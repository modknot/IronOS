/* SPDX-License-Identifier: GPL-2.0 */
/*
 * head, hhea, maxp, hmtx, loca, glyf and cmap format 4. The segment count
 * is not bounded, so the thousands of segments in the GB2312 face still
 * resolve. Bounds checked, integer only, never allocates.
 */
#include <ironos/io/font.h>
#include <ironos/io/print.h>
#include <ironos/io/string.h>
#include <ironos/io/types.h>

#ifdef FONT_RASTER_DEBUG
#include <ironos/io/print.h>
#endif

#include "font-internal.h"

struct ttf_face {
	const u8 *data;
	u32 length;
	u32 units_per_em;
	u16 num_glyphs;
	u16 num_hmetrics;
	s16 ascent;
	s16 descent;
	u32 loca_off;
	u32 loca_len;
	u32 glyf_off;
	u32 glyf_len;
	u32 hmtx_off;
	u32 hmtx_len;
	u32 cmap_off;
	u32 cmap_len;
	u16 cmap_sub;
	u16 index_to_loc;
	int valid;
};

static struct ttf_face faces[4];
static int face_count;

static u16 be16(const u8 *p)
{
	return (u16)(((u16)p[0] << 8) | p[1]);
}

static s16 bes16(const u8 *p)
{
	return (s16)be16(p);
}

static u32 be32(const u8 *p)
{
	return ((u32)p[0] << 24) | ((u32)p[1] << 16) |
	       ((u32)p[2] << 8) | p[3];
}

static int in_range(u32 off, u32 len, u32 total)
{
	return off <= total && len <= total - off;
}

static u32 table_off(const u8 *data, u32 length, const char *tag)
{
	u32 n, i;
	u32 tagv;

	if (length < 12)
		return 0;
	tagv = be32((const u8 *)tag);
	n = be16(data + 4);
	if (n > 64)
		return 0;
	if (!in_range(12, n * 16, length))
		return 0;

	for (i = 0; i < n; i++) {
		const u8 *rec = data + 12 + i * 16;

		if (be32(rec) == tagv) {
			u32 off = be32(rec + 8);
			u32 len = be32(rec + 12);

			if (in_range(off, len, length))
				return off;
		}
	}
	return 0;
}

static u32 table_len(const u8 *data, u32 length, const char *tag)
{
	u32 n, i;
	u32 tagv;

	if (length < 12)
		return 0;
	tagv = be32((const u8 *)tag);
	n = be16(data + 4);
	if (n > 64 || !in_range(12, n * 16, length))
		return 0;
	for (i = 0; i < n; i++) {
		const u8 *rec = data + 12 + i * 16;

		if (be32(rec) == tagv) {
			u32 off = be32(rec + 8);
			u32 len = be32(rec + 12);

			if (in_range(off, len, length))
				return len;
		}
	}
	return 0;
}

static u16 find_cmap_sub(const struct ttf_face *f)
{
	const u8 *c;
	u16 n, i;
	u32 best = 0;

	if (!f->cmap_off || f->cmap_len < 4)
		return 0;
	c = f->data + f->cmap_off;
	n = be16(c + 2);
	if (n > 32 || !in_range(4, n * 8, f->cmap_len))
		return 0;

	for (i = 0; i < n; i++) {
		u16 platform = be16(c + 4 + i * 8);
		u16 encoding = be16(c + 6 + i * 8);
		u32 off = be32(c + 8 + i * 8);

		if (off >= f->cmap_len || off + 6 > f->cmap_len)
			continue;
		/*
		 * Prefer Windows Unicode BMP (3/1); accept Unicode 0/3.  The
		 * subset faces use format 4, but keeping the check here makes
		 * malformed fonts fall back safely.
		 */
		if (((platform == 3 && encoding == 1) ||
		     (platform == 0 && encoding == 3)) &&
		    be16(c + off) == 4) {
			best = off;
		}
	}
	return (u16)best;
}

struct ttf_face *font_ttf_open(const u8 *data, u32 length)
{
	struct ttf_face *f;
	u32 head, hhea, maxp, hmtx, loca, glyf, cmap;

	if (!data || length < 12 || face_count >= 4)
		return 0;
	if (be32(data) != 0x00010000 && be32(data) != 0x74727565)
		return 0;

	head = table_off(data, length, "head");
	hhea = table_off(data, length, "hhea");
	maxp = table_off(data, length, "maxp");
	hmtx = table_off(data, length, "hmtx");
	loca = table_off(data, length, "loca");
	glyf = table_off(data, length, "glyf");
	cmap = table_off(data, length, "cmap");
	if (!head || !hhea || !maxp || !hmtx || !loca || !glyf || !cmap)
		return 0;
	if (head + 54 > length || hhea + 36 > length || maxp + 6 > length)
		return 0;

	f = &faces[face_count++];
	memset(f, 0, sizeof(*f));
	f->data = data;
	f->length = length;
	f->units_per_em = be16(data + head + 18);
	if (f->units_per_em < 16 || f->units_per_em > 16384)
		return 0;
	f->num_glyphs = be16(data + maxp + 4);
	f->num_hmetrics = be16(data + hhea + 34);
	f->ascent = bes16(data + hhea + 4);
	f->descent = bes16(data + hhea + 6);
	f->index_to_loc = bes16(data + head + 50);
	f->loca_off = loca;
	f->loca_len = table_len(data, length, "loca");
	f->glyf_off = glyf;
	f->glyf_len = table_len(data, length, "glyf");
	f->hmtx_off = hmtx;
	f->hmtx_len = table_len(data, length, "hmtx");
	f->cmap_off = cmap;
	f->cmap_len = table_len(data, length, "cmap");
	f->cmap_sub = find_cmap_sub(f);
	f->valid = f->cmap_sub != 0 && f->num_glyphs > 0 &&
		   f->num_hmetrics > 0;
	return f->valid ? f : 0;
}

static u32 loca_offset(const struct ttf_face *f, unsigned int glyph)
{
	u32 off;

	if (!f->loca_off || glyph >= f->num_glyphs)
		return 0;
	if (f->index_to_loc == 0) {
		if (f->loca_off + glyph * 2 + 2 > f->length)
			return 0;
		off = (u32)be16(f->data + f->loca_off + glyph * 2) * 2;
	} else {
		if (f->loca_off + glyph * 4 + 4 > f->length)
			return 0;
		off = be32(f->data + f->loca_off + glyph * 4);
	}
	if (off >= f->glyf_len)
		return 0;
	return off;
}

int font_ttf_glyph_index(const struct ttf_face *f, unsigned int cp)
{
	const u8 *sub;
	u16 seg_count;
	u16 i;
	u32 end_off, start_off, delta_off, range_off;

	if (!f || !f->valid || !f->cmap_sub || cp > 0xffff)
		return 0;
	sub = f->data + f->cmap_off + f->cmap_sub;
	if (be16(sub) != 4)
		return 0;
	seg_count = be16(sub + 6) / 2;
	if (seg_count == 0)
		return 0;
	end_off = 14;
	start_off = end_off + seg_count * 2 + 2;
	delta_off = start_off + seg_count * 2;
	range_off = delta_off + seg_count * 2;

	for (i = 0; i < seg_count; i++) {
		u16 end = be16(sub + end_off + i * 2);
		u16 start = be16(sub + start_off + i * 2);
		u16 delta = be16(sub + delta_off + i * 2);
		u16 ro = be16(sub + range_off + i * 2);

		if (cp > end)
			continue;
		if (cp < start)
			return 0;
		if (ro == 0)
			return (u16)(cp + delta) % f->num_glyphs;
		{
			u32 addr = range_off + i * 2 + ro +
				   (u32)(cp - start) * 2;

			if (addr + 2 > f->cmap_len)
				return 0;
			{
				u16 g = be16(sub + addr);

				if (g != 0)
					g = (u16)(g + delta);
				return g % f->num_glyphs;
			}
		}
	}
	return 0;
}

static void load_simple_glyph(struct ttf_outline *outline, const u8 *glyph,
			      u32 glyph_len, u32 units)
{
	int ncontours;
	int i;
	static u16 end_pts[TTF_MAX_CONTOURS];
	static u8 flags[TTF_MAX_POINTS];
	static s16 xs[TTF_MAX_POINTS];
	static s16 ys[TTF_MAX_POINTS];
	int npoints;
	int p;
	const u8 *flagp;
	const u8 *xp;
	const u8 *yp;
	int ilen;

	memset(outline, 0, sizeof(*outline));
	if (glyph_len < 10)
		return;
	ncontours = bes16(glyph);
	if (ncontours <= 0 || ncontours > TTF_MAX_CONTOURS)
		return;

	if ((u32)(10 + ncontours * 2) > glyph_len)
		return;
	for (i = 0; i < ncontours; i++)
		end_pts[i] = be16(glyph + 10 + i * 2);
	if (end_pts[ncontours - 1] >= TTF_MAX_POINTS)
		return;
	npoints = end_pts[ncontours - 1] + 1;
	if (npoints <= 0)
		return;

	ilen = be16(glyph + 10 + ncontours * 2);
	flagp = glyph + 12 + ncontours * 2 + ilen;
	if (flagp > glyph + glyph_len)
		return;

	p = 0;
	while (p < npoints && flagp < glyph + glyph_len) {
		u8 fl = *flagp++;
		int repeat = 1;

		if (fl & 8) {
			if (flagp >= glyph + glyph_len)
				break;
			repeat += *flagp++;
		}
		while (repeat-- > 0 && p < npoints)
			flags[p++] = fl;
	}
	if (p != npoints)
		return;

#ifdef FONT_RASTER_DEBUG
	printf("parse contours=%d npoints=%d ends=%d,%d flags=%02x,%02x\n",
	       ncontours, npoints, end_pts[0], end_pts[ncontours - 1],
	       flags[0], flags[1]);
#endif
	xp = flagp;
	for (i = 0; i < npoints; i++) {
		int delta = 0;

		if (flags[i] & 2) {
			if (xp >= glyph + glyph_len)
				return;
			delta = *xp++;
			if (!(flags[i] & 16))
				delta = -delta;
		} else if (!(flags[i] & 16)) {
			if (xp + 2 > glyph + glyph_len)
				return;
			delta = bes16(xp);
			xp += 2;
		}
		xs[i] = (s16)delta;
	}

	yp = xp;
	for (i = 0; i < npoints; i++) {
		int delta = 0;

		if (flags[i] & 4) {
			if (yp >= glyph + glyph_len)
				return;
			delta = *yp++;
			if (!(flags[i] & 32))
				delta = -delta;
		} else if (!(flags[i] & 32)) {
			if (yp + 2 > glyph + glyph_len)
				return;
			delta = bes16(yp);
			yp += 2;
		}
		ys[i] = (s16)delta;
	}

	{
		int x = 0, y = 0;

		for (i = 0; i < npoints; i++) {
			x += xs[i];
			y += ys[i];
			outline->points[i].x = x;
			outline->points[i].y = y;
			outline->points[i].on_curve = (flags[i] & 1) != 0;
		}
	}
	outline->ncontours = ncontours;
	for (i = 0; i < ncontours; i++)
		outline->ends[i] = end_pts[i];
	outline->npoints = npoints;
#ifdef FONT_RASTER_DEBUG
	for (i = 0; i < npoints; i++)
		printf(" pt%d %d,%d on=%d\n", i, outline->points[i].x,
		       outline->points[i].y, outline->points[i].on_curve);
#endif
	(void)units;
}

int font_ttf_glyph(struct ttf_face *f, unsigned int cp, int px,
		   struct font_glyph *glyph)
{
	static struct ttf_outline outline;
	u32 goff, gend;
	u32 advance;
	int gid;

	if (!f || !f->valid || !glyph || px < 1)
		return 0;
	if (f->units_per_em == 0) {
		io_print("font: glyph face %p has zero units\n", f);
		f->valid = 0;
		return 0;
	}
	memset(glyph, 0, sizeof(*glyph));
	memset(&outline, 0, sizeof(outline));

	gid = font_ttf_glyph_index(f, cp);
	if (gid < 0)
		gid = 0;

	if ((u32)gid < f->num_hmetrics) {
		u32 h = f->hmtx_off + (u32)gid * 4;

		if (h + 2 > f->length)
			return 0;
		advance = be16(f->data + h);
	} else {
		u32 h = f->hmtx_off + ((u32)f->num_hmetrics - 1) * 4;

		if (h + 2 > f->length)
			return 0;
		advance = be16(f->data + h);
	}

	/*
	 * An empty glyph (space) legitimately starts at loca offset zero.  Set
	 * the advance before deciding whether there is an outline to rasterise.
	 */
	glyph->advance = (int)((advance * (u32)px + f->units_per_em / 2) /
			       f->units_per_em);
	goff = loca_offset(f, (unsigned int)gid);
	if (!goff)
		return font_rasterize(f, &outline, px, glyph);
	gend = loca_offset(f, (unsigned int)gid + 1);
	if (!gend || gend <= goff || gend > f->glyf_len)
		gend = f->glyf_len;
	if (goff >= f->glyf_len)
		return font_rasterize(f, &outline, px, glyph);

	load_simple_glyph(&outline, f->data + f->glyf_off + goff,
			  gend - goff, f->units_per_em);
	return font_rasterize(f, &outline, px, glyph);
}

int font_ttf_metrics(const struct ttf_face *f, int px, int *ascent,
		     int *descent, int *line_height)
{
	int a, d, l;

	if (!f || !f->valid || px < 1)
		return -1;
	if (f->units_per_em == 0) {
		io_print("font: metrics face %p has zero units\n", f);
		return -1;
	}
	a = (int)((s32)f->ascent * px / (s32)f->units_per_em);
	d = (int)((s32)(-f->descent) * px / (s32)f->units_per_em);
	if (a < 1)
		a = px * 3 / 4;
	if (d < 0)
		d = 0;
	l = a + d;
	if (l < px + 2)
		l = px + 2;
	if (ascent)
		*ascent = a;
	if (descent)
		*descent = d;
	if (line_height)
		*line_height = l;
	return 0;
}

int font_ttf_units(const struct ttf_face *f)
{
	return f && f->valid ? (int)f->units_per_em : 0;
}
