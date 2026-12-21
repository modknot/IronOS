/* SPDX-License-Identifier: GPL-2.0 */
#include <kernel/block.h>
#include <kernel/errno.h>
#include <kernel/fat32.h>
#include <kernel/fs.h>
#include <kernel/partition.h>
#include <kernel/printk.h>
#include <kernel/string.h>
#include <kernel/types.h>

#include "fat32-priv.h"

struct fat32_info fat32_info;
int fat32_mounted;
u8 fat32_sector[BLOCK_SECTOR_SIZE];

int fat32_mount(void)
{
	u8 *b;
	u32 spc;
	u32 reserved;
	u32 fats;
	u32 fat_sectors;
	u16 fat16_sectors;
	u32 root_cluster;
	u64 total_sectors;
	u64 part_lba = 0;
	u16 sig;
	int i;

	if (!block_ready())
		return -ENODEV;

	for (i = 0; i < part_count(); i++) {
		const struct partition_info *p = part_get(i);

		if (p && p->fs == PART_FS_FAT32) {
			part_lba = p->start_lba;
			break;
		}
	}
	fat32_info.part_lba = part_lba;

	if (block_read(part_lba, 1, fat32_sector) < 0)
		return -EIO;

	b = fat32_sector;
	sig = (u16)(b[510] | (b[511] << 8));
	if (sig != 0xaa55) {
		printk("fat32: no boot signature\n");
		return -EINVAL;
	}

	spc = b[13];
	reserved = *(u16 *)(b + 14);
	fats = b[16];
	fat16_sectors = *(u16 *)(b + 22);
	fat_sectors = *(u32 *)(b + 36);

	if (!spc || fat16_sectors != 0 || fats == 0 || fat_sectors == 0) {
		printk("fat32: not a fat32 volume (spc %u fat %u)\n",
		       spc, fat_sectors);
		return -EINVAL;
	}

	total_sectors = *(u32 *)(b + 32);
	root_cluster = *(u32 *)(b + 44);

	fat32_info.bytes_per_sector = BLOCK_SECTOR_SIZE;
	fat32_info.sectors_per_cluster = spc;
	fat32_info.fat_start = reserved;
	fat32_info.fat_sectors = fat_sectors;
	fat32_info.fat_count = fats;
	fat32_info.data_start = reserved + fats * fat_sectors;
	fat32_info.root_cluster = root_cluster;
	fat32_info.total_clusters = (u32)((total_sectors - fat32_info.data_start) / spc);
	fat32_info.total_sectors = total_sectors;
	fat32_info.free_clusters = 0xffffffffU;

	{
		u32 fat_entries = fat_sectors * (BLOCK_SECTOR_SIZE / 4);

		if (fat32_info.total_clusters + 2 > fat_entries)
			fat32_info.total_clusters = fat_entries - 2;
	}

	if (root_cluster < 2 || root_cluster >= fat32_info.total_clusters + 2) {
		printk("fat32: bad root cluster %u\n", root_cluster);
		return -EINVAL;
	}

	fat32_mounted = 1;

	printk("fat32: volume %llu MiB, cluster %u sectors, root cluster %u\n",
	       (unsigned long long)(total_sectors >> 11), spc, root_cluster);

	return 0;
}

int fat32_ready(void)
{
	return fat32_mounted;
}

const struct fat32_info *fat32_get_info(void)
{
	return &fat32_info;
}

u32 fat32_free_cluster_count(void)
{
	u32 cluster;
	u32 total = fat32_info.total_clusters;
	u32 free_count = 0;

	if (fat32_info.free_clusters != 0xffffffffU)
		return fat32_info.free_clusters;
	if (total < 1 || !fat32_mounted)
		return 0;
	{
		u8 sector_buf[BLOCK_SECTOR_SIZE];
		u32 cached_sector = 0xffffffffU;

		for (cluster = 2; cluster < total + 2; cluster++) {
			u32 byte = cluster * 4;
			u32 sector = fat32_info.fat_start + byte / BLOCK_SECTOR_SIZE;
			u32 off = byte % BLOCK_SECTOR_SIZE;
			u32 value;

			if (sector != cached_sector) {
				if (block_read(fat32_info.part_lba + sector, 1,
					       sector_buf) < 0)
					return 0;
				cached_sector = sector;
			}
			value = *(u32 *)(sector_buf + off) & 0x0fffffffU;
			if (!value)
				free_count++;
		}
	}
	fat32_info.free_clusters = free_count;
	return free_count;
}

static int fat32_resolve_dir(const char *path, u32 *cluster_out)
{
	u32 current = fat32_info.root_cluster;
	const char *p = path;

	if (!p)
		return -EINVAL;
	while (*p == '/')
		p++;
	if (!strncmp(p, "disk/", 5))
		p += 5;
	else if (!strcmp(p, "disk"))
		p += 4;

	while (*p) {
		const char *start;
		char component[NAME_MAX + 1];
		size_t length;
		u32 cluster;
		u32 size;
		u8 attr;
		int ret;

		while (*p == '/')
			p++;
		if (!*p)
			break;
		start = p;
		while (*p && *p != '/')
			p++;
		length = (size_t)(p - start);
		if (length > NAME_MAX)
			return -ENAMETOOLONG;
		memcpy(component, start, length);
		component[length] = '\0';
		ret = fat32_lookup(current, component, &cluster, &size, &attr);
		if (ret < 0)
			return ret;
		if (!(attr & FAT_ATTR_DIR))
			return -ENOTDIR;
		current = cluster;
	}
	*cluster_out = current;
	return 0;
}

int fat32_list(const char *path,
	       int (*cb)(const char *name, u64 size, u8 attr, void *arg),
	       void *arg)
{
	u32 cluster;
	int ret;

	if (!fat32_mounted)
		return -ENODEV;
	ret = fat32_resolve_dir(path, &cluster);
	if (ret < 0)
		return ret;
	return fat32_dir_iterate(cluster, cb, arg);
}
