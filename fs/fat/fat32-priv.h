/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_FAT32_PRIV_H
#define _IRONOS_FAT32_PRIV_H

#include <kernel/block.h>
#include <kernel/fat32.h>
#include <kernel/types.h>

#define FAT_ATTR_DIR	0x10
#define FAT_ATTR_LFN	0x0f
#define FAT_EOC		0x0fffffff
#define DIR_ENTRY_SIZE	32

struct fat32_dir_slot {
	u32 lba;
	u32 off;
};

extern struct fat32_info fat32_info;
extern int fat32_mounted;
extern u8 fat32_sector[BLOCK_SECTOR_SIZE];

int fat32_read_sector(u32 lba);
int fat32_write_sector(u32 lba);
u32 fat32_cluster_to_lba(u32 cluster);
u32 fat32_fat_get(u32 cluster);
int fat32_fat_set(u32 cluster, u32 value);
u32 fat32_alloc_cluster(void);
void fat32_free_chain(u32 cluster);

void fat32_encode_name(const char *name, u8 out[11]);
void fat32_decode_name(const u8 in[11], char *out);
u32 fat32_dir_entry_cluster(u8 *e);
void fat32_set_dir_entry_cluster(u8 *e, u32 cluster);
u32 fat32_dir_entry_size(u8 *e);
int fat32_find_entry_in(u32 dir_cluster, const char *name,
			u32 *entry_lba, u32 *entry_off,
			u32 *first_cluster, u32 *size, u8 *attr);
int fat32_find_entry_info(u32 dir_cluster, const char *name,
			  u32 *entry_lba, u32 *entry_off,
			  u32 *first_cluster, u32 *size, u8 *attr,
			  struct fat32_dir_slot *lfn_slots, int *lfn_count);
int fat32_resolve_parent(const char *path, u32 *dir_cluster,
			 char *leaf, size_t leaf_size);
int fat32_mkdir_entry(u32 dir_cluster, const char *name);
int fat32_unlink_entry(u32 dir_cluster, const char *name);
int fat32_rename_entry(u32 old_dir, const char *old_name,
		       u32 new_dir, const char *new_name);
int fat32_find_entry(const char *path, u32 *entry_lba, u32 *entry_off,
		     u32 *first_cluster, u32 *size, u8 *attr);
u32 fat32_find_free_dir_slot_in(u32 dir_cluster, u32 *lba_out, u32 *off_out);

#endif /* _IRONOS_FAT32_PRIV_H */
