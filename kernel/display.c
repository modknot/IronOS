/* SPDX-License-Identifier: GPL-2.0 */
#include <kernel/display.h>
#include <kernel/mm.h>
#include <kernel/proc.h>
#include <kernel/string.h>

#define DISPLAY_MAX_PAGES 8192

static u64 fb_phys;
static u32 fb_w;
static u32 fb_h;
static u32 fb_stride;
static u32 fb_format;
static u64 fb_phys_pages[DISPLAY_MAX_PAGES];
static u64 fb2_phys;
static u32 fb2_w;
static u32 fb2_h;
static u32 fb2_stride;
static u32 fb2_format;

void display_init(u64 phys, u32 width, u32 height, u32 stride, u32 format)
{
	fb_phys = phys;
	fb_w = width;
	fb_h = height;
	fb_stride = stride;
	fb_format = format;
}

void display_init_second(u64 phys, u32 width, u32 height, u32 stride,
			 u32 format)
{
	fb2_phys = phys;
	fb2_w = width;
	fb2_h = height;
	fb2_stride = stride;
	fb2_format = format;
}

int display_info(struct ironos_display *out)
{
	u64 bytes;
	u64 pages;

	if (!out || !fb_phys || !fb_w || !fb_h)
		return -1;
	memset(out, 0, sizeof(*out));
	out->width = fb_w;
	out->height = fb_h;
	out->stride = fb_stride;
	out->format = fb_format;
	out->scale = 100;
	out->phys = fb_phys;
	out->pixel_size = 4;
	bytes = (u64)fb_stride * fb_h * 4;
	pages = ((fb_phys & 0xfffULL) + bytes + 0xfffULL) >> 12;
	if (pages > DISPLAY_MAX_PAGES)
		pages = DISPLAY_MAX_PAGES;
	if (fb2_phys && fb2_w && fb2_h) {
		u64 bytes2 = (u64)fb2_stride * fb2_h * 4;
		u64 pages2 = ((fb2_phys & 0xfffULL) + bytes2 + 0xfffULL) >> 12;

		out->monitors = 2;
		out->offset2 = (u32)pages * 4096;
		out->width2 = fb2_w;
		out->height2 = fb2_h;
		out->stride2 = fb2_stride;
		out->format2 = fb2_format;
		out->phys2 = fb2_phys;
		out->pages2 = (u32)pages2;
	} else {
		out->monitors = 1;
	}
	out->pages = (u32)pages;
	return 0;
}

void *display_map_user(void)
{
	u64 base = fb_phys & ~0xfffULL;
	u64 bytes = (u64)fb_stride * fb_h * 4;
	u32 pages = (u32)(((fb_phys & 0xfffULL) + bytes + 0xfffULL) >> 12);
	u32 i;
	u64 map;

	if (!fb_phys || !fb_w || !fb_h)
		return (void *)-1;
	if (pages > DISPLAY_MAX_PAGES)
		return (void *)-1;
	for (i = 0; i < pages; i++)
		fb_phys_pages[i] = base + (u64)i * PAGE_SIZE;
	if (fb2_phys && fb2_w && fb2_h) {
		u64 base2 = fb2_phys & ~0xfffULL;
		u64 bytes2 = (u64)fb2_stride * fb2_h * 4;
		u32 pages2 = (u32)(((fb2_phys & 0xfffULL) + bytes2 + 0xfffULL) >> 12);

		if (pages + pages2 > DISPLAY_MAX_PAGES)
			return (void *)-1;
		for (i = 0; i < pages2; i++)
			fb_phys_pages[pages + i] = base2 + (u64)i * PAGE_SIZE;
		pages += pages2;
	}
	map = user_mem_map_phys(fb_phys_pages, pages, 3);
	if ((s64)map < 0)
		return (void *)-1;
	return (void *)(uintptr_t)map;
}