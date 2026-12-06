/* Host-side glyph probe for the IronOS TrueType rasteriser. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#include "kernel/font.h"
#include "kernel/mm.h"

void *rust_kzalloc(size_t size)
{
	return calloc(1, size);
}

void rust_kfree(const void *ptr)
{
	free((void *)ptr);
}

static unsigned char *read_file(const char *path, unsigned int *len)
{
	FILE *f = fopen(path, "rb");
	long n;
	unsigned char *p;

	if (!f)
		return NULL;
	fseek(f, 0, SEEK_END);
	n = ftell(f);
	rewind(f);
	p = malloc((size_t)n);
	fread(p, 1, (size_t)n, f);
	fclose(f);
	*len = (unsigned int)n;
	return p;
}

int main(int argc, char **argv)
{
	unsigned int len = 0;
	unsigned char *data;
	struct ttf_face *face;
	int ch = argc > 2 ? atoi(argv[2]) : 'T';
	int px = argc > 3 ? atoi(argv[3]) : 14;
	struct font_glyph g;

	data = read_file(argc > 1 ? argv[1] : "assets/fonts/notosans-regular.ttf", &len);
	if (!data)
		return 1;
	face = font_ttf_open(data, len);
	if (!face) {
		printf("open failed\n");
		return 1;
	}
	printf("units=%d glyphidx=%d\n", font_ttf_units(face),
	       font_ttf_glyph_index(face, (unsigned)ch));
	if (font_ttf_glyph(face, (unsigned)ch, px, &g) < 0)
		return 1;
	printf("glyph '%c' w=%d h=%d left=%d top=%d advance=%d\n",
	       ch, g.w, g.h, g.left, g.top, g.advance);
	for (int y = 0; y < g.h; y++) {
		for (int x = 0; x < g.w; x++) {
			int a = g.bitmap[(size_t)y * g.w + x];
			putchar(a > 200 ? '#' : a > 120 ? '+' : a > 40 ? '.' : ' ');
		}
		putchar('\n');
	}
	return 0;
}
