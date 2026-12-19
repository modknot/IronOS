/* SPDX-License-Identifier: GPL-2.0 */
#include <kernel/errno.h>
#include <kernel/mm.h>
#include <kernel/printk.h>
#include <kernel/proc.h>
#include <kernel/string.h>
#include <kernel/types.h>

#define SHM_SEGMENTS 4
#define SHM_PAGES_MAX 16

struct shm_segment {
	u32 used;
	u32 key;
	u32 pages;
	u64 phys[SHM_PAGES_MAX];
};

static struct shm_segment shm_segments[SHM_SEGMENTS];

int shm_open(u32 key, u32 pages)
{
	struct shm_segment *free_slot = NULL;
	u32 i;

	if (!pages || pages > SHM_PAGES_MAX)
		return -EINVAL;
	for (i = 0; i < SHM_SEGMENTS; i++) {
		struct shm_segment *seg = &shm_segments[i];

		if (seg->used && seg->key == key)
			return seg->pages == pages ? (int)i : -EEXIST;
		if (!seg->used && !free_slot)
			free_slot = seg;
	}
	if (!free_slot)
		return -ENOSPC;

	for (i = 0; i < pages; i++) {
		u64 phys = alloc_pages(1);

		if (!phys) {
			while (i > 0) {
				i--;
				free_pages(free_slot->phys[i], 1);
			}
			return -ENOMEM;
		}
		memset((void *)(uintptr_t)phys, 0, PAGE_SIZE);
		free_slot->phys[i] = phys;
	}
	free_slot->used = 1;
	free_slot->key = key;
	free_slot->pages = pages;
	return (int)(free_slot - shm_segments);
}

u64 shm_map(int id, u32 prot)
{
	struct shm_segment *seg;

	if (id < 0 || id >= SHM_SEGMENTS)
		return (u64)-EINVAL;
	seg = &shm_segments[id];
	if (!seg->used)
		return (u64)-EINVAL;
	return user_mem_map_phys(seg->phys, seg->pages, prot);
}