/* SPDX-License-Identifier: GPL-2.0 */
#include <kernel/block.h>
#include <kernel/errno.h>
#include <kernel/printk.h>
#include <kernel/string.h>
#include <kernel/types.h>
#include <kernel/wal.h>

#include "ntfs-priv.h"

u8 ntfs_record_buf[65536] __attribute__((aligned(4096)));
u8 ntfs_cluster_buf[65536] __attribute__((aligned(4096)));
u8 ntfs_index_buf[65536] __attribute__((aligned(4096)));

u16 get_le16(const void *p)
{
	u16 v;

	memcpy(&v, p, sizeof(v));
	return v;
}

u32 get_le32(const void *p)
{
	u32 v;

	memcpy(&v, p, sizeof(v));
	return v;
}

u64 get_le64(const void *p)
{
	u64 v;

	memcpy(&v, p, sizeof(v));
	return v;
}

u64 get_le(const u8 *p, int n)
{
	u64 v = 0;
	int i;

	for (i = 0; i < n; i++)
		v |= (u64)p[i] << (8 * i);
	return v;
}

s64 get_signed(const u8 *p, int n)
{
	s64 v = (s64)get_le(p, n);

	if (n < 8 && (v & (1LL << (n * 8 - 1))))
		v -= 1LL << (n * 8);
	return v;
}

int run_map(const struct ntfs_run *runs, int nruns, u64 vcn,
	    u64 *lcn, int *sparse)
{
	int i;

	for (i = 0; i < nruns; i++) {
		if (vcn >= runs[i].vcn && vcn < runs[i].vcn + runs[i].len) {
			*sparse = runs[i].sparse;
			if (!runs[i].sparse)
				*lcn = runs[i].lcn + (vcn - runs[i].vcn);
			return 0;
		}
	}

	return -ENOENT;
}

int run_read(const struct ntfs_volume *vol, const struct ntfs_run *runs,
	     int nruns, u64 vcn, u32 off, void *buf, u32 len)
{
	u8 sector[512];
	u8 *out = buf;

	while (len) {
		u64 lcn;
		int sparse;
		u32 chunk;

		if (run_map(runs, nruns, vcn, &lcn, &sparse) < 0)
			return -EIO;

		if (sparse) {
			chunk = 512 - (off & 511);
			if (chunk > len)
				chunk = len;
			memset(out, 0, chunk);
		} else {
			u64 lba = vol->part_lba + lcn * vol->sectors_per_cluster +
				  (off >> 9);

			if (wal_ready(&vol->wal)) {
				if (wal_read_sector((struct wal_volume *)&vol->wal,
						    lba, sector) < 0)
					return -EIO;
			} else if (block_read(lba, 1, sector) < 0) {
				return -EIO;
			}

			chunk = 512 - (off & 511);
			if (chunk > len)
				chunk = len;
			memcpy(out, sector + (off & 511), chunk);
		}

		out += chunk;
		len -= chunk;
		off += chunk;
		if (off >= vol->cluster_size) {
			off = 0;
			vcn++;
		}
	}

	return 0;
}

int run_write(const struct ntfs_volume *vol, const struct ntfs_run *runs,
	      int nruns, u64 vcn, u32 off, const void *buf, u32 len)
{
	u8 sector[512];
	const u8 *in = buf;
	int ret;

	while (len) {
		u64 lcn;
		int sparse;
		u32 chunk;
		u64 lba;

		if (run_map(runs, nruns, vcn, &lcn, &sparse) < 0)
			return -EIO;
		if (sparse)
			return -EIO;

		lba = vol->part_lba + lcn * vol->sectors_per_cluster +
		      (off >> 9);

		if (wal_ready(&vol->wal)) {
			if (wal_read_sector((struct wal_volume *)&vol->wal,
					    lba, sector) < 0)
				return -EIO;
		} else if (block_read(lba, 1, sector) < 0) {
			return -EIO;
		}

		chunk = 512 - (off & 511);
		if (chunk > len)
			chunk = len;
		memcpy(sector + (off & 511), in, chunk);

		if (wal_ready(&vol->wal))
			ret = wal_write_sector((struct wal_volume *)&vol->wal, lba, sector);
		else
			ret = block_write(lba, 1, sector);
		if (ret < 0)
			return -EIO;

		in += chunk;
		len -= chunk;
		off += chunk;
		if (off >= vol->cluster_size) {
			off = 0;
			vcn++;
		}
	}

	return 0;
}

int parse_runs(const u8 *attr, u32 attr_len, struct ntfs_run *runs, int max)
{
	const u8 *p;
	const u8 *end;
	u64 vcn = 0;
	u64 lcn = 0;
	int n = 0;

	if (attr_len < 0x20)
		return 0;

	p = attr + get_le16(attr + 0x20);
	end = attr + attr_len;

	while (p < end && n < max) {
		u8 head = *p++;
		int len_size = head & 0x0f;
		int off_size = head >> 4;
		u64 len;
		s64 delta;

		if (!head)
			break;
		if (!len_size || p + len_size + off_size > end)
			break;

		len = get_le(p, len_size);
		p += len_size;

		runs[n].vcn = vcn;
		runs[n].len = len;
		runs[n].sparse = (off_size == 0);

		if (off_size) {
			delta = get_signed(p, off_size);
			p += off_size;
			lcn += (u64)delta;
			runs[n].lcn = lcn;
		}

		vcn += len;
		n++;
	}

	return n;
}

int fixup_record(u8 *rec, u32 size)
{
	u16 usa_off;
	u16 usa_count;
	u16 usn;
	int i;

	if (size < 512 || (memcmp(rec, "FILE", 4) && memcmp(rec, "INDX", 4)))
		return -EINVAL;

	usa_off = get_le16(rec + 4);
	usa_count = get_le16(rec + 6);
	if (usa_count < 2 || usa_off + usa_count * 2 > size)
		return -EINVAL;

	usn = get_le16(rec + usa_off);
	for (i = 1; i < usa_count; i++) {
		u32 at = i * 512 - 2;

		if (at + 2 > size || get_le16(rec + at) != usn)
			return -EIO;
		memcpy(rec + at, rec + usa_off + i * 2, 2);
	}

	return 0;
}

u32 find_attr(const u8 *rec, u32 record_size, u32 type, int named)
{
	u32 pos = get_le16(rec + 0x14);
	u32 end = record_size;

	while (pos + 8 <= end) {
		u32 atype = get_le32(rec + pos);
		u32 len = get_le32(rec + pos + 4);

		if (atype == NTFS_ATTR_END)
			break;
		if (len < 16 || pos + len > end)
			break;
		if (atype == type) {
			int name_len = rec[pos + 9];

			if ((named && name_len) || (!named && !name_len))
				return pos;
		}
		pos += len;
	}

	return 0;
}

int record_info(const struct ntfs_volume *vol, const u8 *rec,
		int *is_dir, u64 *size)
{
	u32 flags = get_le16(rec + 0x16);
	u32 data;

	*is_dir = !!(flags & NTFS_FILE_DIR);
	*size = 0;

	data = find_attr(rec, vol->record_size, NTFS_ATTR_DATA, 0);
	if (!data)
		return 0;

	if (rec[data + 8]) {
		/* TODO: compressed $DATA is rejected here, not decoded. */
		if (get_le32(rec + data + 0x0c) & 0x0001)
			return -ENOSYS;
		*size = get_le64(rec + data + 0x30);
	} else {
		*size = get_le32(rec + data + 0x10);
	}

	return 0;
}

int read_record(struct ntfs_volume *vol, u64 record, u8 **out)
{
	u8 *buf = ntfs_record_buf;
	u64 byte = record * vol->record_size;
	u64 vcn = byte / vol->cluster_size;
	u32 off = (u32)(byte % vol->cluster_size);

	if (run_read(vol, vol->mft_runs, vol->mft_nruns, vcn, off, buf,
		     vol->record_size) < 0)
		return -EIO;

	if (fixup_record(buf, vol->record_size) < 0)
		return -EIO;

	*out = buf;
	return 0;
}
