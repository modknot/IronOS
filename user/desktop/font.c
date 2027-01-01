/* SPDX-License-Identifier: GPL-2.0 */
#include <ironos/io/font.h>
#include <ironos/io/gfx.h>
#include <ironos/io/memory.h>
#include <ironos/io/print.h>
#include <ironos/io/string.h>
#include <ironos/io/types.h>

#include "font-internal.h"

extern unsigned long io_critical_enter(void);
extern void io_critical_leave(unsigned long flags);

#define FONT_ASCII_FIRST	32
#define FONT_ASCII_LAST		126
#define FONT_ASCII_COUNT	(FONT_ASCII_LAST - FONT_ASCII_FIRST + 1)
#define FONT_SLOT_COUNT		6
#define FONT_CJK_CACHE_COUNT	256

extern const unsigned char font_noto_sans_start[];
extern const unsigned char font_noto_sans_end[];
extern const unsigned char font_noto_sans_semibold_start[];
extern const unsigned char font_noto_sans_semibold_end[];
extern const unsigned char font_noto_sans_mono_start[];
extern const unsigned char font_noto_sans_mono_end[];
extern const unsigned char font_noto_sans_sc_start[];
extern const unsigned char font_noto_sans_sc_end[];
extern const unsigned char font_noto_sans_kr_start[];
extern const unsigned char font_noto_sans_kr_end[];

static const int slot_sizes[FONT_SLOT_COUNT] = {
	FONT_PX_CAPTION, FONT_PX_BODY, FONT_PX_TITLE,
	FONT_PX_SUBTITLE, FONT_PX_DISPLAY, FONT_PX_CLOCK
};

struct glyph_cache {
	int valid;
	int px;
	int cp;
	struct font_glyph glyph;
};

static struct ttf_face *faces[FONT_ROLE_COUNT];
static struct ttf_face *cjk_face;
static struct ttf_face *hangul_face;
static struct glyph_cache cache[FONT_ROLE_COUNT][FONT_SLOT_COUNT]
				[FONT_ASCII_COUNT];
static struct glyph_cache cjk_cache[FONT_ROLE_COUNT][FONT_SLOT_COUNT]
				    [FONT_CJK_CACHE_COUNT];
static int font_initialized;
static int current_scale = 100;
static int cache_scale = -1;

void font_debug_addrs(void)
{
}

static struct glyph_cache *glyph_for_ascii(int role, int slot, int ch);
static struct glyph_cache *glyph_for_cp(int role, int slot, unsigned int cp);

static int slot_for(int logical_px)
{
	int i;
	int best = 0;
	int dist = 0x7fffffff;

	for (i = 0; i < FONT_SLOT_COUNT; i++) {
		int d = slot_sizes[i] > logical_px ?
			slot_sizes[i] - logical_px : logical_px - slot_sizes[i];

		if (d < dist) {
			dist = d;
			best = i;
		}
	}
	return best;
}

static struct ttf_face *face_for(int role)
{
	if (role < 0 || role >= FONT_ROLE_COUNT)
		role = FONT_ROLE_UI;
	if (faces[role])
		return faces[role];
	return faces[FONT_ROLE_UI];
}

/*
 * Decode one UTF-8 sequence and advance *sp.  Invalid or truncated input
 * yields U+FFFD and consumes one byte, so no loop can get stuck.
 */
static unsigned int utf8_next(const char **sp)
{
	const unsigned char *p = (const unsigned char *)*sp;
	unsigned int b = p[0];

	if (b < 0x80) {
		*sp = (const char *)(p + 1);
		return b;
	}
	if ((b & 0xe0) == 0xc0 && p[1] && (p[1] & 0xc0) == 0x80) {
		*sp = (const char *)(p + 2);
		return ((b & 0x1f) << 6) | (p[1] & 0x3f);
	}
	if ((b & 0xf0) == 0xe0 && p[1] && p[2] &&
	    (p[1] & 0xc0) == 0x80 && (p[2] & 0xc0) == 0x80) {
		*sp = (const char *)(p + 3);
		return ((b & 0x0f) << 12) | ((p[1] & 0x3f) << 6) |
		       (p[2] & 0x3f);
	}
	if ((b & 0xf8) == 0xf0 && p[1] && p[2] && p[3] &&
	    (p[1] & 0xc0) == 0x80 && (p[2] & 0xc0) == 0x80 &&
	    (p[3] & 0xc0) == 0x80) {
		*sp = (const char *)(p + 4);
		return ((b & 0x07) << 18) | ((p[1] & 0x3f) << 12) |
		       ((p[2] & 0x3f) << 6) | (p[3] & 0x3f);
	}

	*sp = (const char *)(p + 1);
	return 0xfffd;
}

/* East Asian wide characters occupy two mono cells in the terminal. */
static int is_wide_cp(unsigned int cp)
{
	return (cp >= 0x1100 && cp <= 0x115f) ||
	       (cp >= 0x2e80 && cp <= 0xa4cf) ||
	       (cp >= 0xac00 && cp <= 0xd7a3) ||
	       (cp >= 0xf900 && cp <= 0xfaff) ||
	       (cp >= 0xfe10 && cp <= 0xfe19) ||
	       (cp >= 0xfe30 && cp <= 0xfe6f) ||
	       (cp >= 0xff00 && cp <= 0xff60) ||
	       (cp >= 0xffe0 && cp <= 0xffe6);
}

static void cache_clear(void)
{
	int r, s, c;

	if (!font_initialized)
		return;
	for (r = 0; r < FONT_ROLE_COUNT; r++) {
		for (s = 0; s < FONT_SLOT_COUNT; s++) {
			for (c = 0; c < FONT_ASCII_COUNT; c++) {
				struct font_glyph *g = &cache[r][s][c].glyph;

				if (g->bitmap)
					io_mem_free(g->bitmap);
				memset(&cache[r][s][c], 0,
				       sizeof(cache[r][s][c]));
			}
			for (c = 0; c < FONT_CJK_CACHE_COUNT; c++) {
				struct font_glyph *g = &cjk_cache[r][s][c].glyph;

				if (g->bitmap)
					io_mem_free(g->bitmap);
				memset(&cjk_cache[r][s][c], 0,
				       sizeof(cjk_cache[r][s][c]));
			}
		}
	}
	cache_scale = -1;
}

int font_init(void)
{
	if (font_initialized)
		return 0;
	memset(faces, 0, sizeof(faces));
	faces[FONT_ROLE_UI] = font_ttf_open(font_noto_sans_start,
					    (u32)(font_noto_sans_end -
						  font_noto_sans_start));
	faces[FONT_ROLE_UI_BOLD] = font_ttf_open(font_noto_sans_semibold_start,
						  (u32)(font_noto_sans_semibold_end -
							font_noto_sans_semibold_start));
	faces[FONT_ROLE_MONO] = font_ttf_open(font_noto_sans_mono_start,
					       (u32)(font_noto_sans_mono_end -
						     font_noto_sans_mono_start));
	cjk_face = font_ttf_open(font_noto_sans_sc_start,
				 (u32)(font_noto_sans_sc_end -
				       font_noto_sans_sc_start));
	hangul_face = font_ttf_open(font_noto_sans_kr_start,
				    (u32)(font_noto_sans_kr_end -
					  font_noto_sans_kr_start));
	font_initialized = 1;
	cache_clear();
	if (faces[FONT_ROLE_UI]) {
		io_print("font: Noto Sans TTF active\n");
	} else {
		io_print("font: TTF unavailable, bitmap fallback\n");
	}
	font_debug_addrs();
	if (cjk_face && font_ttf_glyph_index(cjk_face, 0x4e2d))
		io_print("font: Noto Sans SC CJK active\n");
	else
		io_print("font: CJK face unavailable\n");
	if (hangul_face && font_ttf_glyph_index(hangul_face, 0xd55c))
		io_print("font: Noto Sans KR Hangul active\n");
	return faces[FONT_ROLE_UI] ? 0 : -1;
}

void font_set_scale(int scale)
{
	unsigned long flags;

	if (scale < 50)
		scale = 50;
	if (scale > 300)
		scale = 300;
	if (current_scale == scale && cache_scale == scale)
		return;
	flags = io_critical_enter();
	current_scale = scale;
	/*
	 * Glyph masks are size-specific.  Rebuild the cache when the DPI
	 * step changes so 125% gets genuinely larger outlines, not magnified
	 * 100% masks.
	 */
	if (cache_scale != scale)
		cache_clear();
	io_critical_leave(flags);
}

/*
 * Rasterise a small character set ahead of the first paint.  The clock
 * face and the terminal's mono face are the two expensive cold-cache
 * cases; warming them during boot keeps the start menu responsive while
 * an app window is being created.
 */
void font_prewarm(int role, int logical_px, const char *chars)
{
	int slot;
	const char *p;
	unsigned long flags;

	if (!font_ready() || !chars)
		return;
	flags = io_critical_enter();
	slot = slot_for(logical_px);
	for (p = chars; *p; ) {
		unsigned int cp = utf8_next(&p);

		(void)glyph_for_cp(role, slot, cp);
	}
	io_critical_leave(flags);
}

int font_ready(void)
{
	return font_initialized && faces[FONT_ROLE_UI] != 0;
}

int font_ui_scale(void)
{
	return current_scale;
}

int font_px(int logical_px)
{
	if (logical_px <= 0)
		return 1;
	return (logical_px * current_scale + 50) / 100;
}

int font_line_height(int logical_px)
{
	int ascent, descent, line;
	struct ttf_face *f = face_for(FONT_ROLE_UI);

	if (!f || font_ttf_metrics(f, font_px(logical_px), &ascent,
				   &descent, &line) < 0)
		return font_px(logical_px + 2);
	return line;
}

int font_ascent(int logical_px)
{
	int ascent, descent, line;
	struct ttf_face *f = face_for(FONT_ROLE_UI);

	if (!f || font_ttf_metrics(f, font_px(logical_px), &ascent,
				   &descent, &line) < 0)
		return font_px(logical_px) * 3 / 4;
	return ascent;
}

static struct glyph_cache *glyph_for_ascii(int role, int slot, int ch)
{
	struct glyph_cache *slot_cache;
	struct ttf_face *f;
	int idx;
	int px;

	if (ch < FONT_ASCII_FIRST || ch > FONT_ASCII_LAST)
		return 0;
	if (role < 0 || role >= FONT_ROLE_COUNT)
		role = FONT_ROLE_UI;
	idx = ch - FONT_ASCII_FIRST;
	slot_cache = &cache[role][slot][idx];
	if (slot_cache->valid && cache_scale == current_scale)
		return slot_cache;

	f = face_for(role);
	if (!f)
		return 0;
	memset(slot_cache, 0, sizeof(*slot_cache));
	px = font_px(slot_sizes[slot]);
	if (font_ttf_glyph(f, (unsigned int)ch, px, &slot_cache->glyph) < 0) {
		memset(slot_cache, 0, sizeof(*slot_cache));
		return 0;
	}
	slot_cache->valid = 1;
	slot_cache->px = px;
	slot_cache->cp = ch;
	cache_scale = current_scale;
	return slot_cache;
}

static struct glyph_cache *glyph_for_cp(int role, int slot, unsigned int cp)
{
	struct glyph_cache *slot_cache;
	struct ttf_face *f;
	int idx;
	int px;

	if (cp >= FONT_ASCII_FIRST && cp <= FONT_ASCII_LAST)
		return glyph_for_ascii(role, slot, (int)cp);
	if (cp < 0x80 || (!cjk_face && !hangul_face))
		return 0;
	if (role < 0 || role >= FONT_ROLE_COUNT)
		role = FONT_ROLE_UI;
	idx = (int)(cp % FONT_CJK_CACHE_COUNT);
	slot_cache = &cjk_cache[role][slot][idx];
	if (slot_cache->valid && cache_scale == current_scale &&
	    slot_cache->cp == (int)cp)
		return slot_cache;

	f = cjk_face;
	if (slot_cache->glyph.bitmap)
		io_mem_free(slot_cache->glyph.bitmap);
	memset(slot_cache, 0, sizeof(*slot_cache));
	px = font_px(slot_sizes[slot]);
	if (!f || !font_ttf_glyph_index(f, cp)) {
		f = hangul_face;
		if (!f || !font_ttf_glyph_index(f, cp))
			return 0;
	}
	if (font_ttf_glyph(f, cp, px, &slot_cache->glyph) < 0) {
		memset(slot_cache, 0, sizeof(*slot_cache));
		return 0;
	}
	slot_cache->valid = 1;
	slot_cache->px = px;
	slot_cache->cp = (int)cp;
	cache_scale = current_scale;
	return slot_cache;
}

static int mono_cell(int slot)
{
	struct glyph_cache *g = glyph_for_ascii(FONT_ROLE_MONO, slot, 'M');

	if (g && g->glyph.advance > 0)
		return g->glyph.advance;
	return font_px(slot_sizes[slot]) / 2;
}

int font_text_width(int role, const char *s, int logical_px)
{
	int slot = slot_for(logical_px);
	int width = 0;
	unsigned long flags;

	if (!s)
		return 0;
	if (!font_ready())
		return (int)strlen(s) * 8;
	flags = io_critical_enter();
	while (*s) {
		unsigned int cp = utf8_next(&s);
		struct glyph_cache *g = glyph_for_cp(role, slot, cp);

		if (!g) {
			width += font_px(slot_sizes[slot]) / 2;
		} else if (role == FONT_ROLE_MONO && is_wide_cp(cp)) {
			width += mono_cell(slot) * 2;
		} else {
			width += g->glyph.advance;
		}
	}
	io_critical_leave(flags);
	return width;
}

void font_draw_text(int x, int y, const char *s, u32 fg, u32 bg,
		    int logical_px, int role, int opaque)
{
	int slot = slot_for(logical_px);
	int cx = x;
	int line_h = font_line_height(logical_px);
	unsigned long flags;

	if (!s || !font_ready())
		return;
	flags = io_critical_enter();
	if (role < 0 || role >= FONT_ROLE_COUNT)
		role = FONT_ROLE_UI;

	while (*s) {
		unsigned int cp = utf8_next(&s);
		struct glyph_cache *gc;
		struct font_glyph *g;
		int adv;
		int draw_x;

		gc = glyph_for_cp(role, slot, cp);
		if (!gc) {
			adv = font_px(slot_sizes[slot]) / 2;
			if (opaque)
				gfx_fill(cx, y, adv, line_h, bg);
			cx += adv;
			continue;
		}
		g = &gc->glyph;
		adv = g->advance;
		if (adv <= 0)
			adv = font_px(slot_sizes[slot]) / 2;
		draw_x = cx;
		if (role == FONT_ROLE_MONO && is_wide_cp(cp)) {
			int cell = mono_cell(slot) * 2;

			adv = cell;
			draw_x = cx + (cell - g->w) / 2 - g->left;
		}
		if (opaque)
			gfx_fill(cx, y, adv, line_h, bg);
		if (g->bitmap && g->w > 0 && g->h > 0) {
			for (int gy = 0; gy < g->h; gy++) {
				for (int gx = 0; gx < g->w; gx++) {
					u8 a = g->bitmap[(size_t)gy * g->w + gx];

					if (a)
						gfx_blend_pixel(draw_x + g->left + gx,
								y + g->top + gy,
								fg, a);
				}
			}
		}
		cx += adv;
	}
	io_critical_leave(flags);
}
