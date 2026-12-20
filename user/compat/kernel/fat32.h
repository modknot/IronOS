/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_FAT32_H
#define _IRONOS_FAT32_H
#include <kernel/types.h>
struct fat32_info {
	u32 bytes_per_sector;
	u32 sectors_per_cluster;
	u32 fat_start;
	u32 fat_sectors;
	u32 fat_count;
	u32 data_start;
	u32 root_cluster;
	u32 total_clusters;
	u64 total_sectors;
	u64 part_lba;
};
int fat32_ready(void);
const struct fat32_info *fat32_get_info(void);
int fat32_list(const char *path,
	       int (*cb)(const char *name, u64 size, u8 attr, void *arg),
	       void *arg);
int fat32_read(const char *path, void *buf, u32 max);
int fat32_write(const char *path, const void *buf, u32 len);
#endif
