/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_FAT32_LFN_H
#define _IRONOS_FAT32_LFN_H

#include <kernel/types.h>
#include "fat32-priv.h"

#define FAT_LFN_MAX_ENTRIES 20
#define FAT_LFN_CHARS_PER_ENTRY 13

struct fat32_lfn_state {
	struct fat32_dir_slot slots[FAT_LFN_MAX_ENTRIES];
	u8 chunks[FAT_LFN_MAX_ENTRIES][FAT_LFN_CHARS_PER_ENTRY];
	u8 expected;
	u8 checksum;
	u8 max_ordinal;
	u8 count;
	int active;
};

void fat32_lfn_begin(struct fat32_lfn_state *state);
int fat32_lfn_add(struct fat32_lfn_state *state, const u8 *entry,
		  u32 lba, u32 off);
int fat32_lfn_resolve(const struct fat32_lfn_state *state,
		      const u8 short_name[11], char *name, size_t size);

int fat32_name_equal(const char *left, const char *right);
int fat32_lfn_valid_name(const char *name);
u8 fat32_short_checksum(const u8 short_name[11]);
int fat32_write_dir_entries(u32 dir_cluster, const char *name, u8 attr,
			    u32 first_cluster, u32 size);

#endif /* _IRONOS_FAT32_LFN_H */