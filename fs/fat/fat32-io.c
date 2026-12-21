/* SPDX-License-Identifier: GPL-2.0 */
#include <kernel/block.h>
#include <kernel/errno.h>
#include <kernel/string.h>
#include <kernel/types.h>

#include "fat32-priv.h"

int fat32_read_sector(u32 lba)
{
	return block_read(fat32_info.part_lba + lba, 1, fat32_sector);
}

int fat32_write_sector(u32 lba)
{
	return block_write(fat32_info.part_lba + lba, 1, fat32_sector);
}

u32 fat32_cluster_to_lba(u32 cluster)
{
	return fat32_info.data_start +
	       (cluster - 2) * fat32_info.sectors_per_cluster;
}

u32 fat32_fat_get(u32 cluster)
{
	u32 off = cluster * 4;
	u32 sec = fat32_info.fat_start + off / BLOCK_SECTOR_SIZE;

	if (fat32_read_sector(sec) < 0)
		return FAT_EOC;

	return *(u32 *)(fat32_sector + off % BLOCK_SECTOR_SIZE) & 0x0fffffff;
}

int fat32_fat_set(u32 cluster, u32 value)
{
	u32 off = cluster * 4;
	u32 rel = off / BLOCK_SECTOR_SIZE;
	u32 pos = off % BLOCK_SECTOR_SIZE;
	u32 i;

	for (i = 0; i < fat32_info.fat_count; i++) {
		u32 sec = fat32_info.fat_start + i * fat32_info.fat_sectors + rel;
		u32 old;

		if (fat32_read_sector(sec) < 0)
			return -EIO;

		old = *(u32 *)(fat32_sector + pos);
		*(u32 *)(fat32_sector + pos) = (old & 0xf0000000u) |
					       (value & 0x0fffffffu);

		if (fat32_write_sector(sec) < 0)
			return -EIO;
	}

	return 0;
}

static u32 fat32_alloc_hint = 2;

u32 fat32_alloc_cluster(void)
{
	u32 total = fat32_info.total_clusters;
	u32 start;
	u32 i;

	if (total < 1)
		return 0;
	if (fat32_alloc_hint < 2 || fat32_alloc_hint >= total + 2)
		fat32_alloc_hint = 2;
	start = fat32_alloc_hint;

	for (i = 0; i < total; i++) {
		u32 c = start + i;

		if (c >= total + 2)
			c -= total;
		if (fat32_fat_get(c) != 0)
			continue;

		/* Reserve the cluster before the chain is linked. */
		if (fat32_fat_set(c, FAT_EOC) < 0)
			return 0;
		fat32_alloc_hint = c + 1 < total + 2 ? c + 1 : 2;
		if (fat32_info.free_clusters != 0xffffffffU &&
		    fat32_info.free_clusters)
			fat32_info.free_clusters--;
		return c;
	}

	return 0;
}

void fat32_free_chain(u32 cluster)
{
	while (cluster >= 2 && cluster < FAT_EOC) {
		u32 next = fat32_fat_get(cluster);

		if (next == cluster)
			break;
		if (fat32_fat_set(cluster, 0) < 0)
			break;
		if (cluster < fat32_alloc_hint)
			fat32_alloc_hint = cluster;
		if (fat32_info.free_clusters != 0xffffffffU)
			fat32_info.free_clusters++;
		cluster = next;
	}
}
