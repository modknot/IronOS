/* SPDX-License-Identifier: GPL-2.0 */
#include <kernel/block.h>
#include <kernel/errno.h>
#include <kernel/string.h>
#include <kernel/types.h>
#include <kernel/wal.h>

#include "ntfs-priv.h"

static int write_record(struct ntfs_volume *vol, u64 record, u8 *rec)
{
	u16 usa_off = get_le16(rec + 4);
	u16 usa_count = get_le16(rec + 6);
	u16 usn = get_le16(rec + usa_off);
	u64 byte = record * vol->record_size;
	u64 vcn = byte / vol->cluster_size;
	u32 off = (u32)(byte % vol->cluster_size);
	int i;

	if (usa_count < 2 || usa_off + usa_count * 2 > vol->record_size)
		return -EIO;

	/* Restore the on-disk update-sequence trailers before writing. */
	for (i = 1; i < usa_count; i++)
		memcpy(rec + i * 512 - 2, rec + usa_off, 2);

	if (run_write(vol, vol->mft_runs, vol->mft_nruns, vcn, off,
		      rec, vol->record_size) < 0)
		return -EIO;
	(void)usn;

	return block_flush();
}

ssize_t ntfs_write(struct ntfs_volume *vol, u64 record, const void *buf,
		   size_t count, u64 pos)
{
	u8 *rec;
	u32 data;
	u64 size;
	u64 alloc;
	u64 initialized;
	u32 attr_len;
	int txn;
	ssize_t ret;

	if (read_record(vol, record, &rec) < 0)
		return -EIO;

	data = find_attr(rec, vol->record_size, NTFS_ATTR_DATA, 0);
	if (!data)
		return -EIO;
	if (get_le16(rec + 0x16) & NTFS_FILE_DIR)
		return -EISDIR;
	if (get_le32(rec + data + 0x0c) & 0x0001)
		return -ENOSYS;

	if (!count)
		return 0;

	txn = wal_begin();
	if (txn < 0)
		txn = 0;

	attr_len = get_le32(rec + data + 4);
	if (rec[data + 8]) {
		struct ntfs_run runs[NTFS_RUN_MAX];
		int nruns = parse_runs(rec + data, attr_len, runs, NTFS_RUN_MAX);

		if (!nruns) {
			ret = -EIO;
			goto out;
		}

		alloc = get_le64(rec + data + 0x28);
		size = get_le64(rec + data + 0x30);
		initialized = get_le64(rec + data + 0x38);
		if (pos >= alloc) {
			ret = -EFBIG;
			goto out;
		}
		if (count > alloc - pos)
			count = (size_t)(alloc - pos);

		if (run_write(vol, runs, nruns, pos / vol->cluster_size,
			      (u32)(pos % vol->cluster_size), buf,
			      (u32)count) < 0) {
			ret = -EIO;
			goto out;
		}

		if (pos + count > size)
			size = pos + count;
		if (pos + count > initialized)
			initialized = pos + count;
		memcpy(rec + data + 0x30, &size, 8);
		memcpy(rec + data + 0x38, &initialized, 8);
	} else {
		u32 value_off = get_le16(rec + data + 0x14);
		u32 capacity = attr_len - value_off;

		size = get_le32(rec + data + 0x10);
		if (pos >= capacity) {
			ret = -EFBIG;
			goto out;
		}
		if (count > capacity - pos)
			count = (size_t)(capacity - pos);

		memcpy(rec + data + value_off + pos, buf, count);
		if (pos + count > size)
			size = pos + count;
		*(u32 *)(rec + data + 0x10) = (u32)size;
	}

	if (write_record(vol, record, rec) < 0) {
		ret = -EIO;
		goto out;
	}

	if (txn)
		(void)wal_commit();
	ret = (ssize_t)count;
	return ret;

out:
	if (txn)
		(void)wal_abort();
	return ret;
}


int ntfs_stat(struct ntfs_volume *vol, u64 record, int *is_dir, u64 *size)
{
	u8 *rec;

	if (read_record(vol, record, &rec) < 0)
		return -EIO;

	return record_info(vol, rec, is_dir, size);
}

ssize_t ntfs_read(struct ntfs_volume *vol, u64 record, void *buf,
		  size_t count, u64 pos)
{
	u8 *rec;
	u32 data;
	u64 size;

	if (read_record(vol, record, &rec) < 0)
		return -EIO;

	data = find_attr(rec, vol->record_size, NTFS_ATTR_DATA, 0);
	if (!data)
		return 0;

	if (get_le16(rec + 0x16) & NTFS_FILE_DIR)
		return -EISDIR;

	if (rec[data + 8]) {
		struct ntfs_run runs[NTFS_RUN_MAX];
		int nruns;
		u32 attr_len = get_le32(rec + data + 4);
		u32 off = (u32)(pos % vol->cluster_size);

		if (get_le32(rec + data + 0x0c) & 0x0001)
			return -ENOSYS;

		size = get_le64(rec + data + 0x30);
		if (pos >= size)
			return 0;
		if (count > size - pos)
			count = (size_t)(size - pos);

		nruns = parse_runs(rec + data, attr_len, runs, NTFS_RUN_MAX);
		if (!nruns)
			return -EIO;

		if (run_read(vol, runs, nruns, pos / vol->cluster_size,
			     off, buf, (u32)count) < 0)
			return -EIO;

		return (ssize_t)count;
	}

	size = get_le32(rec + data + 0x10);
	if (pos >= size)
		return 0;
	if (count > size - pos)
		count = (size_t)(size - pos);

	{
		u32 value_off = get_le16(rec + data + 0x14);

		memcpy(buf, rec + data + value_off + pos, count);
	}

	return (ssize_t)count;
}
