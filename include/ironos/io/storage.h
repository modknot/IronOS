/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_IO_STORAGE_H
#define _IRONOS_IO_STORAGE_H

#ifdef __cplusplus
extern "C" {
#endif

#include <ironos/io/types.h>

struct io_fat32_info {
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

struct io_ntfs_mount_info {
	char name[8];
	u32 start_lba;
	u64 sectors;
	int bootable;
};

#define NTFS_MAX_MOUNTS 8

int block_ready(void);
u64 block_sectors(void);
int block_flush(void);
int fat32_ready(void);
const struct io_fat32_info *fat32_get_info(void);
int fat32_list(const char *path,
	       int (*cb)(const char *name, u64 size, u8 attr, void *arg),
	       void *arg);
int fat32_read(const char *path, void *buf, u32 max);
int fat32_write(const char *path, const void *buf, u32 len);
int ntfs_mount_count(void);
const struct io_ntfs_mount_info *ntfs_mount_get(int index);
int ext2_wal_ready(void);
u32 ext2_wal_generation(void);
u32 ext2_wal_recovered(void);

#ifdef __cplusplus
}
#endif

#endif /* _IRONOS_IO_STORAGE_H */
