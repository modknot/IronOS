/* SPDX-License-Identifier: GPL-2.0 */
#include <kernel/errno.h>
#include <kernel/fs.h>
#include <kernel/string.h>
#include <kernel/types.h>

#include "fat32-lfn.h"
#include "fat32-priv.h"

/* Encode "NAME.EXT" into an 8.3 directory name field. */
void fat32_encode_name(const char *name, u8 out[11])
{
	int i = 0;
	int j;

	memset(out, ' ', 11);

	while (*name && *name != '.' && i < 8) {
		char c = *name++;

		if (c >= 'a' && c <= 'z')
			c = (char)(c - 32);
		out[i++] = (u8)c;
	}

	while (*name && *name != '.')
		name++;

	if (*name == '.') {
		name++;
		for (j = 8; *name && j < 11; j++) {
			char c = *name++;

			if (c >= 'a' && c <= 'z')
				c = (char)(c - 32);
			out[j] = (u8)c;
		}
	}
}

void fat32_decode_name(const u8 in[11], char *out)
{
	int i = 0;
	int j;

	for (j = 0; j < 8 && in[j] != ' '; j++)
		out[i++] = (char)in[j];

	for (j = 8; j < 11 && in[j] != ' '; j++) {
		if (j == 8)
			out[i++] = '.';
		out[i++] = (char)in[j];
	}

	out[i] = '\0';
}

u32 fat32_dir_entry_cluster(u8 *e)
{
	return ((u32)(e[21] & 0x0f) << 24) | ((u32)e[20] << 16) |
	       ((u32)e[27] << 8) | e[26];
}

void fat32_set_dir_entry_cluster(u8 *e, u32 cluster)
{
	e[20] = (u8)(cluster >> 16);
	e[21] = (u8)((cluster >> 24) & 0x0f);
	e[26] = (u8)(cluster & 0xff);
	e[27] = (u8)((cluster >> 8) & 0xff);
}

u32 fat32_dir_entry_size(u8 *e)
{
	return *(u32 *)(e + 28);
}

int fat32_find_entry_info(u32 dir_cluster, const char *name,
			  u32 *entry_lba, u32 *entry_off,
			  u32 *first_cluster, u32 *size, u8 *attr,
			  struct fat32_dir_slot *lfn_slots, int *lfn_count)
{
	struct fat32_lfn_state lfn;
	char long_name[NAME_MAX + 1];
	char short_name[NAME_MAX + 1];
	u32 cluster = dir_cluster;
	u32 lba;
	int i;
	int j;

	if (!fat32_mounted)
		return -ENODEV;
	if (cluster < 2)
		return -EINVAL;

	fat32_lfn_begin(&lfn);
	while (cluster >= 2 && cluster < FAT_EOC) {
		for (i = 0; i < (int)fat32_info.sectors_per_cluster; i++) {
			lba = fat32_cluster_to_lba(cluster) + (u32)i;
			if (fat32_read_sector(lba) < 0)
				return -EIO;
			for (j = 0; j < BLOCK_SECTOR_SIZE / DIR_ENTRY_SIZE;
			     j++) {
				u8 *e = fat32_sector + j * DIR_ENTRY_SIZE;
				int lfn_ok;
				int match = 0;

				if (e[0] == 0)
					return -ENOENT;
				if (e[0] == 0xe5) {
					fat32_lfn_begin(&lfn);
					continue;
				}
				if ((e[11] & 0x3f) == FAT_ATTR_LFN) {
					(void)fat32_lfn_add(&lfn, e, lba, (u32)j);
					continue;
				}
				if (e[11] & 0x08) {
					fat32_lfn_begin(&lfn);
					continue;
				}

				lfn_ok = fat32_lfn_resolve(&lfn, e, long_name,
							   sizeof(long_name));
				if (lfn_ok && fat32_name_equal(long_name, name))
					match = 1;
				if (!match) {
					fat32_decode_name(e, short_name);
					if (fat32_name_equal(short_name, name))
						match = 1;
				}
				if (match) {
					*entry_lba = lba;
					*entry_off = (u32)j;
					*first_cluster =
						fat32_dir_entry_cluster(e);
					*size = fat32_dir_entry_size(e);
					*attr = e[11];
					if (lfn_slots && lfn_count) {
						int count = 0;

						if (lfn_ok && lfn.active &&
						    lfn.count == lfn.max_ordinal)
							count = lfn.count;
						*lfn_count = count;
						for (int k = 0; k < count; k++)
							lfn_slots[k] = lfn.slots[k];
					}
					return 0;
				}
				fat32_lfn_begin(&lfn);
			}
		}
		cluster = fat32_fat_get(cluster);
	}

	return -ENOENT;
}

int fat32_find_entry_in(u32 dir_cluster, const char *name,
			u32 *entry_lba, u32 *entry_off,
			u32 *first_cluster, u32 *size, u8 *attr)
{
	return fat32_find_entry_info(dir_cluster, name, entry_lba, entry_off,
				     first_cluster, size, attr, NULL, NULL);
}

int fat32_resolve_parent(const char *path, u32 *dir_cluster,
			 char *leaf, size_t leaf_size)
{
	const char *p = path;
	u32 current = fat32_info.root_cluster;

	if (!path || !*path)
		return -EINVAL;
	while (*p == '/')
		p++;
	if (!strncmp(p, "disk/", 5))
		p += 5;

	for (;;) {
		const char *start;
		const char *rest;
		char component[NAME_MAX + 1];
		size_t length;
		u32 cluster;
		u32 size;
		u8 attr;
		int ret;

		while (*p == '/')
			p++;
		start = p;
		while (*p && *p != '/')
			p++;
		length = (size_t)(p - start);
		if (!length)
			return -EINVAL;
		if (length > NAME_MAX)
			return -ENAMETOOLONG;
		memcpy(component, start, length);
		component[length] = '\0';

		rest = p;
		while (*rest == '/')
			rest++;
		if (!*rest) {
			if (length + 1 > leaf_size)
				return -ENAMETOOLONG;
			memcpy(leaf, component, length + 1);
			*dir_cluster = current;
			return 0;
		}

		ret = fat32_lookup(current, component, &cluster, &size, &attr);
		if (ret < 0)
			return ret;
		if (!(attr & FAT_ATTR_DIR))
			return -ENOTDIR;
		current = cluster;
	}
}

int fat32_find_entry(const char *path, u32 *entry_lba, u32 *entry_off,
		     u32 *first_cluster, u32 *size, u8 *attr)
{
	char leaf[NAME_MAX + 1];
	u32 dir_cluster;
	int ret;

	ret = fat32_resolve_parent(path, &dir_cluster, leaf, sizeof(leaf));
	if (ret < 0)
		return ret;
	return fat32_find_entry_in(dir_cluster, leaf, entry_lba, entry_off,
				   first_cluster, size, attr);
}

u32 fat32_find_free_dir_slot_in(u32 dir_cluster, u32 *lba_out, u32 *off_out)
{
	u32 cluster = dir_cluster;

	if (cluster < 2)
		return 0;

	while (cluster >= 2 && cluster < FAT_EOC) {
		int i;

		for (i = 0; i < (int)fat32_info.sectors_per_cluster; i++) {
			u32 lba = fat32_cluster_to_lba(cluster) + (u32)i;
			int j;

			if (fat32_read_sector(lba) < 0)
				return 0;
			for (j = 0; j < BLOCK_SECTOR_SIZE / DIR_ENTRY_SIZE;
			     j++) {
				u8 *e = fat32_sector + j * DIR_ENTRY_SIZE;

				if (e[0] == 0 || e[0] == 0xe5) {
					*lba_out = lba;
					*off_out = (u32)j;
					return cluster;
				}
			}
		}
		cluster = fat32_fat_get(cluster);
	}

	return 0;
}

int fat32_lookup(u32 dir_cluster, const char *name,
		 u32 *out_cluster, u32 *out_size, u8 *out_attr)
{
	u32 lba;
	u32 off;
	u32 cluster;
	u32 size;
	u8 attr;
	int ret;

	ret = fat32_find_entry_in(dir_cluster, name, &lba, &off, &cluster,
				  &size, &attr);
	if (ret < 0)
		return ret;

	*out_cluster = cluster;
	*out_size = size;
	*out_attr = attr;
	return 0;
}

int fat32_dir_iterate(u32 dir_cluster,
		      int (*cb)(const char *name, u64 size, u8 attr, void *arg),
		      void *arg)
{
	struct fat32_lfn_state lfn;
	char long_name[NAME_MAX + 1];
	char short_name[NAME_MAX + 1];
	u32 cluster = dir_cluster;
	int i;

	if (!fat32_mounted)
		return -ENODEV;
	if (cluster < 2)
		return -EINVAL;

	fat32_lfn_begin(&lfn);
	while (cluster >= 2 && cluster < FAT_EOC) {
		for (i = 0; i < (int)fat32_info.sectors_per_cluster; i++) {
			u32 lba = fat32_cluster_to_lba(cluster) + (u32)i;
			int j;

			if (fat32_read_sector(lba) < 0)
				return -EIO;
			for (j = 0; j < BLOCK_SECTOR_SIZE / DIR_ENTRY_SIZE;
			     j++) {
				u8 *e = fat32_sector + j * DIR_ENTRY_SIZE;
				const char *name;

				if (e[0] == 0)
					return 0;
				if (e[0] == 0xe5) {
					fat32_lfn_begin(&lfn);
					continue;
				}
				if ((e[11] & 0x3f) == FAT_ATTR_LFN) {
					(void)fat32_lfn_add(&lfn, e, lba, (u32)j);
					continue;
				}
				if (e[11] & 0x08) {
					fat32_lfn_begin(&lfn);
					continue;
				}
				if (fat32_lfn_resolve(&lfn, e, long_name,
						      sizeof(long_name))) {
					name = long_name;
				} else {
					fat32_decode_name(e, short_name);
					name = short_name;
				}
				fat32_lfn_begin(&lfn);
				if (cb &&
				    cb(name, fat32_dir_entry_size(e), e[11], arg) < 0)
					return 0;
			}
		}
		cluster = fat32_fat_get(cluster);
	}

	return 0;
}