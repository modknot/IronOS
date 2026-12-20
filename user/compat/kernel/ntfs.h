/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_NTFS_H
#define _IRONOS_NTFS_H
#define NTFS_MAX_MOUNTS 8
struct ntfs_mount_info { char name[8]; u32 start_lba; u64 sectors; int bootable; };
int ntfs_mount_count(void);
const struct ntfs_mount_info *ntfs_mount_get(int index);
#endif
