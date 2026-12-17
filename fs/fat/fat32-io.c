/* SPDX-License-Identifier: GPL-2.0 */
#include <kernel/block.h>
#include <kernel/errno.h>
#include <kernel/string.h>
#include <kernel/types.h>
#include <kernel/wal.h>

#include "fat32-priv.h"

int fat32_read_sector(u32 lba)
{
	return block_read(fat32_info.part_lba + lba, 1, fat32_sector);
}

int fat32_write_sector(u32 lba)
{
	return wal_write_sector(fat32_info.part_lba + lba, fat32_sector);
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

u32 fat32_alloc_cluster(void)
{
	u32 c;

	for (c = 2; c < fat32_info.total_clusters + 2; c++) {
		if (fat32_fat_get(c) != 0)
			continue;

		/* Reserve the cluster before the chain is linked. */
		if (fat32_fat_set(c, FAT_EOC) < 0)
			return 0;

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
		cluster = next;
	}
}
