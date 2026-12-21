/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_PARTITION_H
#define _IRONOS_PARTITION_H

#include <kernel/types.h>

#define PART_MAX 16
#define PART_FS_UNKNOWN 0
#define PART_FS_FAT32 1
#define PART_FS_NTFS 2
#define PART_FS_EXT2 3
#define PART_FS_EXFAT 4

struct partition_info {
	int used;
	int scheme;		/* 1 = MBR, 2 = GPT */
	int index;		/* one-based slot in the table */
	int bootable;
	u8 type;		/* MBR type byte or zero for GPT */
	u64 start_lba;
	u64 sectors;
	int fs;
};

int part_scan(void);
int part_count(void);
const struct partition_info *part_get(int index);
void part_print(void);
const char *part_fs_name(int fs);

#endif /* _IRONOS_PARTITION_H */
