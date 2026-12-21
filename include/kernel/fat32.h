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
	u32 free_clusters;
};

int fat32_mount(void);
int fat32_ready(void);
const struct fat32_info *fat32_get_info(void);
u32 fat32_free_cluster_count(void);

int fat32_list(const char *path,
	       int (*cb)(const char *name, u64 size, u8 attr, void *arg),
	       void *arg);
int fat32_read(const char *path, void *buf, u32 max);
int fat32_write(const char *path, const void *buf, u32 len);
int fat32_write_entry(u32 dir_cluster, const char *name,
		      const void *buf, u32 len);

/*
 * Cluster-addressed helpers used by the VFS bridge.  Directories are
 * identified by their first cluster, files by cluster plus size.
 */
int fat32_lookup(u32 dir_cluster, const char *name,
		 u32 *out_cluster, u32 *out_size, u8 *out_attr);
int fat32_dir_iterate(u32 dir_cluster,
		      int (*cb)(const char *name, u64 size, u8 attr, void *arg),
		      void *arg);
int fat32_read_data(u32 start_cluster, u32 file_size, void *buf, u32 max,
		    u32 pos);
void fat32_vfs_init(void);

#endif /* _IRONOS_FAT32_H */
