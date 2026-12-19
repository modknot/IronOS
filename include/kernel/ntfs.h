/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_NTFS_H
#define _IRONOS_NTFS_H

#include <kernel/types.h>

struct ntfs_volume;

struct ntfs_volume *ntfs_open(u64 part_lba);
u64 ntfs_root_record(struct ntfs_volume *vol);
int ntfs_stat(struct ntfs_volume *vol, u64 record, int *is_dir, u64 *size);
int ntfs_lookup(struct ntfs_volume *vol, u64 dir_record, const char *name,
		u64 *out_record, u64 *out_size, int *out_dir);
int ntfs_readdir(struct ntfs_volume *vol, u64 dir_record,
		 int (*cb)(const char *name, u64 size, int is_dir, void *arg),
		 void *arg);
ssize_t ntfs_read(struct ntfs_volume *vol, u64 record, void *buf,
		  size_t count, u64 pos);
ssize_t ntfs_write(struct ntfs_volume *vol, u64 record, const void *buf,
		   size_t count, u64 pos);
int ntfs_create(struct ntfs_volume *vol, u64 dir_record, const char *name,
		int is_dir, u64 *out_record);
int ntfs_unlink(struct ntfs_volume *vol, u64 dir_record, const char *name);
int ntfs_rename(struct ntfs_volume *vol, u64 old_dir, const char *old_name,
		u64 new_dir, const char *new_name);
int ntfs_mount_all(void);

#define NTFS_MAX_MOUNTS 8

struct ntfs_mount_info {
	char name[8];
	u32 start_lba;
	u64 sectors;
	int bootable;
};

int ntfs_mount_count(void);
const struct ntfs_mount_info *ntfs_mount_get(int index);

#endif /* _IRONOS_NTFS_H */
