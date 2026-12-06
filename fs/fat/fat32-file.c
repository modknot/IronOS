/* SPDX-License-Identifier: GPL-2.0 */
#include <kernel/block.h>
#include <kernel/errno.h>
#include <kernel/fat32.h>
#include <kernel/string.h>
#include <kernel/types.h>
#include <kernel/wal.h>

#include "fat32-priv.h"

int fat32_read(const char *path, void *buf, u32 max)
{
	u32 lba;
	u32 off;
	u32 cluster;
	u32 size;
	u8 attr;
	u8 *out = buf;
	u32 done = 0;

	if (!fat32_mounted)
		return -ENODEV;

	if (fat32_find_entry(path, &lba, &off, &cluster, &size, &attr) < 0)
		return -ENOENT;

	if (attr & FAT_ATTR_DIR)
		return -EISDIR;

	while (cluster >= 2 && cluster < FAT_EOC && done < max) {
		for (u32 s = 0; s < fat32_info.sectors_per_cluster; s++) {
			u32 copy;
			u32 src;

			if (done >= size)
				break;

			if (fat32_read_sector(fat32_cluster_to_lba(cluster) + s) < 0)
				return -EIO;

			copy = size - done;
			if (copy > BLOCK_SECTOR_SIZE)
				copy = BLOCK_SECTOR_SIZE;
			if (done + copy > max)
				copy = max - done;

			src = 0;
			while (copy) {
				out[done] = fat32_sector[src];
				done++;
				src++;
				copy--;
			}

			if (done >= max || done >= size)
				break;
		}

		cluster = fat32_fat_get(cluster);
	}

	return (int)done;
}

static int write_file_data(u32 first_cluster, const u8 *buf, u32 len)
{
	u32 cluster = first_cluster;
	u32 off = 0;

	if (!len)
		return 0;
	if (cluster < 2)
		return -EINVAL;

	while (off < len) {
		u32 s;

		for (s = 0; s < fat32_info.sectors_per_cluster; s++) {
			u32 lba = fat32_cluster_to_lba(cluster) + s;
			u32 chunk = 0;

			memset(fat32_sector, 0, BLOCK_SECTOR_SIZE);
			if (off < len) {
				chunk = len - off;
				if (chunk > BLOCK_SECTOR_SIZE)
					chunk = BLOCK_SECTOR_SIZE;
				memcpy(fat32_sector, buf + off, (size_t)chunk);
				off += chunk;
			}

			if (fat32_write_sector(lba) < 0)
				return -EIO;
		}

		if (off < len) {
			u32 next = fat32_alloc_cluster();

			if (!next)
				return -ENOSPC;
			if (fat32_fat_set(cluster, next) < 0)
				return -EIO;
			cluster = next;
		}
	}

	return fat32_fat_set(cluster, FAT_EOC);
}

int fat32_write_entry(u32 dir_cluster, const char *name,
		      const void *buf, u32 len)
{
	u32 lba;
	u32 off;
	u32 cluster;
	u32 size;
	u8 attr;
	u8 name11[11];
	u8 *e;
	u32 first;
	u32 slot_lba;
	u32 slot_off;
	int txn;
	int err = -EIO;

	if (!fat32_mounted)
		return -ENODEV;
	if (dir_cluster < 2)
		return -EINVAL;

	txn = wal_begin();
	if (txn < 0)
		txn = 0;

	if (fat32_find_entry_in(dir_cluster, name, &lba, &off, &cluster, &size,
				&attr) == 0) {
		if (attr & FAT_ATTR_DIR) {
			err = -EISDIR;
			goto fail;
		}

		/* Rebuild the file chain instead of trying to splice it. */
		if (cluster >= 2)
			fat32_free_chain(cluster);

		if (len) {
			first = fat32_alloc_cluster();
			if (!first) {
				err = -ENOSPC;
				goto fail;
			}
			{
				int w = write_file_data(first, (const u8 *)buf, len);

				if (w < 0) {
					err = w;
					goto fail;
				}
			}
		} else {
			first = 0;
		}

		if (fat32_read_sector(lba) < 0)
			goto fail;
		e = fat32_sector + off * DIR_ENTRY_SIZE;
		fat32_set_dir_entry_cluster(e, first);
		*(u32 *)(e + 28) = len;
		if (fat32_write_sector(lba) < 0)
			goto fail;

		if (txn)
			(void)wal_commit();
		return block_flush();
	}

	if (!fat32_find_free_dir_slot_in(dir_cluster, &slot_lba, &slot_off)) {
		err = -ENOSPC;
		goto fail;
	}

	if (len) {
		first = fat32_alloc_cluster();
		if (!first) {
			err = -ENOSPC;
			goto fail;
		}
		if (write_file_data(first, (const u8 *)buf, len) < 0)
			goto fail;
	} else {
		first = 0;
	}

	if (fat32_read_sector(slot_lba) < 0)
		goto fail;

	e = fat32_sector + slot_off * DIR_ENTRY_SIZE;
	memset(e, 0, DIR_ENTRY_SIZE);
	fat32_encode_name(name, name11);
	memcpy(e, name11, 11);
	e[11] = 0x20;
	fat32_set_dir_entry_cluster(e, first);
	*(u32 *)(e + 28) = len;

	if (fat32_write_sector(slot_lba) < 0)
		goto fail;

	if (txn)
		(void)wal_commit();
	return block_flush();

fail:
	if (txn)
		(void)wal_abort();
	return err;
}

int fat32_write(const char *path, const void *buf, u32 len)
{
	while (*path == '/')
		path++;
	if (!strncmp(path, "disk/", 5))
		path += 5;

	if (!*path)
		return -EINVAL;

	return fat32_write_entry(fat32_info.root_cluster, path, buf, len);
}

static void fat32_make_dot_entry(u8 *e, const char *name, u32 cluster)
{
	memset(e, 0, DIR_ENTRY_SIZE);
	e[0] = '.';
	if (name[1] == '.')
		e[1] = '.';
	e[11] = FAT_ATTR_DIR;
	fat32_set_dir_entry_cluster(e, cluster);
}

static int fat32_init_dir_cluster(u32 cluster, u32 parent)
{
	u32 s;

	for (s = 0; s < fat32_info.sectors_per_cluster; s++) {
		memset(fat32_sector, 0, BLOCK_SECTOR_SIZE);
		if (s == 0) {
			fat32_make_dot_entry(fat32_sector, ".", cluster);
			fat32_make_dot_entry(fat32_sector + DIR_ENTRY_SIZE, "..",
					     parent);
		}
		if (fat32_write_sector(fat32_cluster_to_lba(cluster) + s) < 0)
			return -EIO;
	}

	return 0;
}

int fat32_mkdir_entry(u32 dir_cluster, const char *name)
{
	u32 lba;
	u32 off;
	u32 old_cluster;
	u32 old_size;
	u8 old_attr;
	u32 slot_lba;
	u32 slot_off;
	u32 child;
	u8 name11[11];
	u8 *e;
	int txn;
	int err = -EIO;

	if (!fat32_mounted)
		return -ENODEV;
	if (dir_cluster < 2 || !name || !*name)
		return -EINVAL;

	if (fat32_find_entry_in(dir_cluster, name, &lba, &off, &old_cluster,
				&old_size, &old_attr) == 0)
		return -EEXIST;

	if (!fat32_find_free_dir_slot_in(dir_cluster, &slot_lba, &slot_off))
		return -ENOSPC;

	txn = wal_begin();
	if (txn < 0)
		txn = 0;

	child = fat32_alloc_cluster();
	if (!child) {
		err = -ENOSPC;
		goto fail;
	}
	if (fat32_init_dir_cluster(child, dir_cluster) < 0)
		goto fail;
	if (fat32_fat_set(child, FAT_EOC) < 0)
		goto fail;

	if (fat32_read_sector(slot_lba) < 0)
		goto fail;

	e = fat32_sector + slot_off * DIR_ENTRY_SIZE;
	memset(e, 0, DIR_ENTRY_SIZE);
	fat32_encode_name(name, name11);
	memcpy(e, name11, 11);
	e[11] = FAT_ATTR_DIR;
	fat32_set_dir_entry_cluster(e, child);
	*(u32 *)(e + 28) = 0;

	if (fat32_write_sector(slot_lba) < 0)
		goto fail;

	if (txn)
		(void)wal_commit();
	return block_flush();

fail:
	if (txn)
		(void)wal_abort();
	return err;
}

static int fat32_dir_empty(u32 cluster)
{
	u32 current = cluster;
	u8 *e;
	int i;

	while (current >= 2 && current < FAT_EOC) {
		for (i = 0; i < (int)fat32_info.sectors_per_cluster; i++) {
			if (fat32_read_sector(fat32_cluster_to_lba(current) + i) < 0)
				return -EIO;
			for (int j = 0; j < BLOCK_SECTOR_SIZE / DIR_ENTRY_SIZE; j++) {
				e = fat32_sector + j * DIR_ENTRY_SIZE;

				if (e[0] == 0)
					return 1;
				if (e[0] == 0xe5 || (e[11] & 0x3f) == FAT_ATTR_LFN)
					continue;
				if (e[0] == '.' || !memcmp(e, "..", 2))
					continue;
				return 0;
			}
		}
		current = fat32_fat_get(current);
	}

	return 1;
}

int fat32_unlink_entry(u32 dir_cluster, const char *name)
{
	u32 lba;
	u32 off;
	u32 cluster;
	u32 size;
	u8 attr;
	u8 *e;
	int txn;
	int err;

	if (!fat32_mounted)
		return -ENODEV;
	if (dir_cluster < 2 || !name || !*name)
		return -EINVAL;

	err = fat32_find_entry_in(dir_cluster, name, &lba, &off, &cluster,
				  &size, &attr);
	if (err < 0)
		return err;

	if (attr & FAT_ATTR_DIR) {
		int empty = fat32_dir_empty(cluster);

		if (empty < 0)
			return empty;
		if (!empty)
			return -ENOTEMPTY;
	}

	txn = wal_begin();
	if (txn < 0)
		txn = 0;

	if (cluster >= 2)
		fat32_free_chain(cluster);

	if (fat32_read_sector(lba) < 0) {
		err = -EIO;
		goto fail;
	}
	e = fat32_sector + off * DIR_ENTRY_SIZE;
	e[0] = 0xe5;
	if (fat32_write_sector(lba) < 0) {
		err = -EIO;
		goto fail;
	}

	if (txn)
		(void)wal_commit();
	return block_flush();

fail:
	if (txn)
		(void)wal_abort();
	return err;
}

int fat32_read_data(u32 start_cluster, u32 file_size, void *buf, u32 max,
		    u32 pos)
{
	u32 cluster = start_cluster;
	u32 written = 0;
	u32 cluster_bytes = fat32_info.sectors_per_cluster * BLOCK_SECTOR_SIZE;
	u32 coff = pos;
	u8 *out = buf;

	if (!fat32_mounted || cluster < 2 || pos >= file_size)
		return 0;

	while (coff >= cluster_bytes) {
		cluster = fat32_fat_get(cluster);
		if (cluster < 2 || cluster >= FAT_EOC)
			return 0;
		coff -= cluster_bytes;
	}

	while (written < max && (pos + written) < file_size &&
	       cluster >= 2 && cluster < FAT_EOC) {
		u32 s = coff / BLOCK_SECTOR_SIZE;
		u32 off = coff % BLOCK_SECTOR_SIZE;
		u32 chunk = BLOCK_SECTOR_SIZE - off;
		u32 n;

		if (chunk > max - written)
			chunk = max - written;
		if (chunk > file_size - (pos + written))
			chunk = file_size - (pos + written);

		if (fat32_read_sector(fat32_cluster_to_lba(cluster) + s) < 0)
			return written ? (int)written : -EIO;

		for (n = 0; n < chunk; n++)
			out[written + n] = fat32_sector[off + n];

		written += chunk;
		coff += chunk;

		if (coff >= cluster_bytes) {
			coff -= cluster_bytes;
			cluster = fat32_fat_get(cluster);
		}
	}

	return (int)written;
}
