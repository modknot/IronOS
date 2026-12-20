/* SPDX-License-Identifier: GPL-2.0 */
#include <ironos/io/font.h>
#include <ironos/io/memory.h>
#include <ironos/io/string.h>
#include <ironos/io/types.h>

#include "font-internal.h"

#ifdef FONT_RASTER_DEBUG
#include <ironos/io/print.h>
#define FDBG(...) printf(__VA_ARGS__)
#else
#define FDBG(...) do { } while (0)
#endif

#define FONT_MAX_BITMAP		64
#define FONT_SUB		8
#define FONT_CURVE_STEPS	12

struct edge {
	int x0, y0;
	int x1, y1;
};

static struct edge edges[TTF_MAX_EDGES];
static int nr_edges;
static int outline_min_x, outline_min_y;
static int outline_max_x, outline_max_y;

static struct ttf_point expanded[TTF_MAX_POINTS * 2];
static struct ttf_point rotated[TTF_MAX_POINTS * 2];
static int intersections[TTF_MAX_EDGES];

static int div_floor(int v, int d)
{
	if (v >= 0)
		return v / d;
	return -(((-v) + d - 1) / d);
}

static int div_ceil(int v, int d)
{
	if (v >= 0)
		return (v + d - 1) / d;
	return -((-v) / d);
}

static void reset_bounds(void)
{
	outline_min_x = 0x7fffffff;
	outline_min_y = 0x7fffffff;
	outline_max_x = -0x7fffffff;
	outline_max_y = -0x7fffffff;
}

static void include_point(int x, int y)
{
	if (x < outline_min_x)
		outline_min_x = x;
	if (x > outline_max_x)
		outline_max_x = x;
	if (y < outline_min_y)
		outline_min_y = y;
	if (y > outline_max_y)
		outline_max_y = y;
}

static void add_edge(int x0, int y0, int x1, int y1)
{
	if (nr_edges >= TTF_MAX_EDGES)
		return;
	if (x0 == x1 && y0 == y1)
		return;
	edges[nr_edges].x0 = x0;
	edges[nr_edges].y0 = y0;
	edges[nr_edges].x1 = x1;
	edges[nr_edges].y1 = y1;
	nr_edges++;
	include_point(x0, y0);
	include_point(x1, y1);
}

static void add_quad(int x0, int y0, int cx, int cy, int x1, int y1)
{
	int i;
	int px = x0, py = y0;

	for (i = 1; i <= FONT_CURVE_STEPS; i++) {
		int t = i;
		int u = FONT_CURVE_STEPS - i;
		int x = (x0 * u * u + 2 * cx * u * t + x1 * t * t +
			 FONT_CURVE_STEPS * FONT_CURVE_STEPS / 2) /
			(FONT_CURVE_STEPS * FONT_CURVE_STEPS);
		int y = (y0 * u * u + 2 * cy * u * t + y1 * t * t +
			 FONT_CURVE_STEPS * FONT_CURVE_STEPS / 2) /
			(FONT_CURVE_STEPS * FONT_CURVE_STEPS);

		add_edge(px, py, x, y);
		px = x;
		py = y;
	}
}

static void emit_contour(const struct ttf_outline *outline, int start,
			 int end)
{
	int n = end - start + 1;
	int m = 0;
	int i, s, k;
	struct ttf_point begin;

	if (n <= 0)
		return;

	/* Expand off/off pairs with their implied on-curve midpoint. */
	for (i = 0; i < n; i++) {
		const struct ttf_point *p = &outline->points[start + i];
		const struct ttf_point *q = &outline->points[start +
							     ((i + 1) % n)];

		expanded[m++] = *p;
		if (!p->on_curve && !q->on_curve) {
			struct ttf_point mid;

			mid.x = (p->x + q->x) / 2;
			mid.y = (p->y + q->y) / 2;
			mid.on_curve = 1;
			expanded[m++] = mid;
		}
	}
	if (m <= 1)
		return;

	s = -1;
	for (i = 0; i < m; i++) {
		if (expanded[i].on_curve) {
			s = i;
			break;
		}
	}
	if (s < 0)
		return;

	/* Rotate the closed sequence so that it begins on an on-curve point. */
	for (i = 0; i < m; i++)
		rotated[i] = expanded[(s + i) % m];

	begin = rotated[0];
	k = 0;
	{
		int lx = begin.x, ly = begin.y;

		while (k < m) {
			int idx = (k + 1) % m;
			struct ttf_point cur = rotated[k];
			struct ttf_point next = rotated[idx];

			if (next.on_curve) {
				add_edge(cur.x, cur.y, next.x, next.y);
				lx = next.x;
				ly = next.y;
				k++;
				continue;
			}
			{
				int nidx = (idx + 1) % m;
				struct ttf_point after = rotated[nidx];

				add_quad(cur.x, cur.y, next.x, next.y,
					 after.x, after.y);
				lx = after.x;
				ly = after.y;
				k += 2;
				if (nidx == 0)
					break;
			}
			if (k >= m)
				break;
		}

		/*
		 * A contour ending on an on-curve point still needs the explicit
		 * closing edge, but a traversal that already reached the start
		 * must not emit it twice.
		 */
		if (lx != begin.x || ly != begin.y)
			add_edge(lx, ly, begin.x, begin.y);
	}
}

static void sort_intersections(int *v, int n)
{
	int i, j;

	for (i = 1; i < n; i++) {
		int key = v[i];

		j = i - 1;
		while (j >= 0 && v[j] > key) {
			v[j + 1] = v[j];
			j--;
		}
		v[j + 1] = key;
	}
}

/*
 * Coincident boundaries appear when a contour closes through an edge that
 * another contour already contributed (common in '1', 'l' and box glyphs).
 * Even-odd fill must fold them into one crossing, otherwise the duplicate
 * pair cancels to a zero-width span and the stem knocks out.
 */
static int dedupe_intersections(int *v, int n)
{
	int i, m = 0;

	for (i = 0; i < n; i++) {
		if (m == 0 || v[i] != v[m - 1])
			v[m++] = v[i];
	}
	return m;
}

static int pixel_inside(int x, int *ints, int n)
{
	int i;

	for (i = 0; i + 1 < n; i += 2) {
		if (x >= ints[i] && x < ints[i + 1])
			return 1;
	}
	return 0;
}

int font_rasterize(const struct ttf_face *face, const struct ttf_outline *outline,
		   int px, struct font_glyph *glyph)
{
	int ascent, descent, line;
	int i;
	int x0, y0, x1, y1, w, h;
	int baseline;
	u8 *bitmap;

	if (!face || !outline || !glyph || px < 1)
		return -1;
	if (font_ttf_metrics(face, px, &ascent, &descent, &line) < 0)
		return -1;
	(void)descent;
	(void)line;

	glyph->w = glyph->h = 0;
	glyph->left = glyph->top = 0;
	if (glyph->advance < 0)
		glyph->advance = px / 2;
	if (outline->npoints <= 0 || outline->ncontours <= 0)
		return 0;

	nr_edges = 0;
	reset_bounds();
	{
		int start = 0;

		for (i = 0; i < outline->ncontours; i++) {
			int end = outline->ends[i];

			emit_contour(outline, start, end);
			start = end + 1;
		}
	}
	if (nr_edges == 0)
		return 0;
	FDBG("raw edges=%d units=%d\n", nr_edges, font_ttf_units(face));
	for (i = 0; i < nr_edges; i++)
		FDBG(" r%d %d,%d -> %d,%d\n", i, edges[i].x0, edges[i].y0,
		     edges[i].x1, edges[i].y1);

	/*
	 * Font units are y-up; the framebuffer is y-down.  A point at the
	 * baseline maps to asc; positive font y moves upward on screen.
	 */
	baseline = ascent;
	x0 = 0x7fffffff;
	y0 = 0x7fffffff;
	x1 = -0x7fffffff;
	y1 = -0x7fffffff;

	/*
	 * Convert the font-unit edge list to device 1/64 pixels.  Font units
	 * are y-up; the framebuffer is y-down, so the baseline is subtracted.
	 */
	{
		int units = font_ttf_units(face);

		if (units <= 0)
			return -1;
		for (i = 0; i < nr_edges; i++) {
			int ax = (int)((long long)edges[i].x0 * px * 64 / units);
			int ay = baseline * 64 -
				 (int)((long long)edges[i].y0 * px * 64 / units);
			int bx = (int)((long long)edges[i].x1 * px * 64 / units);
			int by = baseline * 64 -
				 (int)((long long)edges[i].y1 * px * 64 / units);

			if (ax < x0)
				x0 = ax;
			if (bx < x0)
				x0 = bx;
			if (ay < y0)
				y0 = ay;
			if (by < y0)
				y0 = by;
			if (ax > x1)
				x1 = ax;
			if (bx > x1)
				x1 = bx;
			if (ay > y1)
				y1 = ay;
			if (by > y1)
				y1 = by;
			edges[i].x0 = ax;
			edges[i].y0 = ay;
			edges[i].x1 = bx;
			edges[i].y1 = by;
		}
	}

	x0 = div_floor(x0, 64);
	y0 = div_floor(y0, 64);
	x1 = div_ceil(x1, 64);
	y1 = div_ceil(y1, 64);
	{
		long long ww = (long long)x1 - x0;
		long long hh = (long long)y1 - y0;

		if (ww <= 0)
			ww = 1;
		if (hh <= 0)
			hh = 1;
		if (ww > FONT_MAX_BITMAP || hh > FONT_MAX_BITMAP)
			return 0;
		w = (int)ww;
		h = (int)hh;
	}
	FDBG("raster px=%d edges=%d bbox=%d,%d %dx%d baseline=%d\n",
	     px, nr_edges, x0, y0, w, h, baseline);
	for (i = 0; i < nr_edges; i++)
		FDBG(" e%d %d,%d -> %d,%d\n", i, edges[i].x0, edges[i].y0,
		     edges[i].x1, edges[i].y1);

	bitmap = io_mem_zalloc((size_t)w * h);
	if (!bitmap)
		return -1;
	glyph->bitmap = bitmap;
	glyph->w = w;
	glyph->h = h;
	glyph->left = x0;
	glyph->top = y0;

	for (int py = 0; py < h; py++) {
		int coverage[FONT_MAX_BITMAP];
		int pxx;

		for (pxx = 0; pxx < w; pxx++)
			coverage[pxx] = 0;
		for (int sy = 0; sy < FONT_SUB; sy++) {
			int syy = (y0 + py) * 64 + sy * 8 + 4;
			int n = 0;

			for (i = 0; i < nr_edges; i++) {
				int ey0 = edges[i].y0;
				int ey1 = edges[i].y1;
				int lo = ey0 < ey1 ? ey0 : ey1;
				int hi = ey0 < ey1 ? ey1 : ey0;
				int dy = ey1 - ey0;
				long long num;

				if (syy < lo || syy >= hi || dy == 0)
					continue;
				num = (long long)(syy - ey0) *
				      (edges[i].x1 - edges[i].x0);
				intersections[n++] = edges[i].x0 +
						     (int)(num / dy);
			}
			if (n < 2)
				continue;
			sort_intersections(intersections, n);
			n = dedupe_intersections(intersections, n);
#ifdef FONT_RASTER_DEBUG
			if (py == 5) {
				FDBG("row5 sy%d n=%d:", sy, n);
				for (pxx = 0; pxx < n; pxx++)
					FDBG(" %d", intersections[pxx]);
				FDBG("\n");
			}
#endif
			for (pxx = 0; pxx < w; pxx++) {
				for (int sx = 0; sx < FONT_SUB; sx++) {
					int sxx = (x0 + pxx) * 64 + sx * 8 + 4;

					if (pixel_inside(sxx, intersections, n))
						coverage[pxx]++;
				}
			}
		}
		for (pxx = 0; pxx < w; pxx++) {
			if (coverage[pxx]) {
				u8 *dst = bitmap + (size_t)py * w + pxx;

				*dst = (u8)((coverage[pxx] * 255 +
					     FONT_SUB * FONT_SUB / 2) /
					    (FONT_SUB * FONT_SUB));
			}
		}
	}
	return 0;
}
