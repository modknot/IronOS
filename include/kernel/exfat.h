/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_EXFAT_H
#define _IRONOS_EXFAT_H

#include <kernel/types.h>

struct exfat_info {
	u64 part_lba;
	u64 volume_sectors;
	u64 fat_offset;
	u64 fat_length;
	u64 heap_offset;
	u32 cluster_count;
	u32 root_cluster;
	u8 num_fats;
	u8 spc_shift;
	u8 sector_shift;
};

int exfat_mount(void);
int exfat_ready(void);
void exfat_vfs_init(void);
const struct exfat_info *exfat_get_info(void);
u32 exfat_free_clusters(void);

#endif /* _IRONOS_EXFAT_H */
