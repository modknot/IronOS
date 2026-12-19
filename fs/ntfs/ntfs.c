/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Read-only bring-up: boot sector, $MFT runlist, FILE records, index
 * blocks. No compression, encryption, quotas or reparse points.
 */
#include <kernel/block.h>
#include <kernel/mm.h>
#include <kernel/ntfs.h>
#include <kernel/printk.h>
#include <kernel/string.h>
#include <kernel/types.h>

#include "ntfs-priv.h"

u64 ntfs_root_record(struct ntfs_volume *vol)
{
	(void)vol;
	return 5;	/* NTFS reserves record 5 for the root directory */
}

struct ntfs_volume *ntfs_open(u64 part_lba)
{
	u8 vbr[512];
	u8 *cluster;
	u8 *mft0;
	struct ntfs_volume *vol;
	u32 data;
	s8 rec_code;
	s8 idx_code;
	int spc;
	int stage = 1;

	if (block_read(part_lba, 1, vbr) < 0)
		return NULL;
	if (memcmp(vbr + 3, "NTFS    ", 8))
		return NULL;

	if (get_le16(vbr + 0x0b) != 512)
		return NULL;

	spc = vbr[13];
	if (spc < 1 || spc > 128 || (spc & (spc - 1)))
		return NULL;

	vol = kzalloc(sizeof(*vol));
	if (!vol)
		return NULL;
	stage = 2;

	vol->part_lba = part_lba;
	vol->bytes_per_sector = 512;
	vol->sectors_per_cluster = (u32)spc;
	vol->cluster_size = 512u * (u32)spc;
	vol->total_sectors = get_le64(vbr + 0x28);
	vol->mft_lcn = get_le64(vbr + 0x30);

	rec_code = (s8)vbr[0x40];
	if (rec_code < 0)
		vol->record_size = 1u << (-rec_code);
	else
		vol->record_size = (u32)rec_code * vol->cluster_size;
	if (vol->record_size < 512 || vol->record_size > 65536)
		goto bad;
	stage = 3;

	idx_code = (s8)vbr[0x44];
	if (idx_code < 1)
		vol->index_size = vol->cluster_size;
	else
		vol->index_size = (u32)idx_code * vol->cluster_size;
	if (vol->index_size < 512 || vol->index_size > 65536)
		goto bad;
	stage = 4;

	cluster = ntfs_cluster_buf;
	mft0 = ntfs_record_buf;
	if (vol->cluster_size > sizeof(ntfs_cluster_buf) ||
	    vol->record_size > sizeof(ntfs_record_buf))
		goto bad;
	stage = 5;

	if (block_read(part_lba + vol->mft_lcn * vol->sectors_per_cluster,
		       vol->sectors_per_cluster, cluster) < 0)
		goto bad;
	stage = 6;

	memcpy(mft0, cluster, vol->record_size);

	if (fixup_record(mft0, vol->record_size) < 0)
		goto bad;
	stage = 7;

	data = find_attr(mft0, vol->record_size, NTFS_ATTR_DATA, 0);
	if (!data || !mft0[data + 8])
		goto bad;
	stage = 8;

	vol->mft_size = get_le64(mft0 + data + 0x30);
	vol->mft_nruns = parse_runs(mft0 + data, get_le32(mft0 + data + 4),
				    vol->mft_runs, NTFS_RUN_MAX);

	if (!vol->mft_nruns)
		goto bad;
	stage = 9;

	if (vol->total_sectors > WAL_RESERVE_SECTORS * 2) {
		u64 journal_lba = part_lba + vol->total_sectors - WAL_RESERVE_SECTORS;

		if (wal_mount(&vol->wal, journal_lba, part_lba) < 0) {
			if (wal_format(&vol->wal, journal_lba, part_lba) < 0)
				printk("ntfs: WAL unavailable at LBA %llu\n",
				       (unsigned long long)journal_lba);
		}
	}

	vol->ready = 1;
	printk("ntfs: volume at LBA %llu, cluster %u, record %u, MFT %llu bytes\n",
	       (unsigned long long)part_lba,
	       (unsigned int)vol->cluster_size,
	       (unsigned int)vol->record_size,
	       (unsigned long long)vol->mft_size);

	return vol;

bad:
	printk("ntfs: open failed at stage %d\n", stage);
	kfree(vol);
	return NULL;
}
