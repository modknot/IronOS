/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_WAL_H
#define _IRONOS_WAL_H

#include <kernel/types.h>

/*
 * One journal occupies the last WAL_RESERVE_SECTORS of its volume:
 * two header copies, then WAL_MAX_RECORDS records of two sectors each.
 * Header Copy A sits at journal_lba, copy B at journal_lba + 1; records
 * start at journal_lba + 2.  All fields are little-endian on disk.
 */
#define WAL_MAGIC		"IRONWAL2"
#define WAL_REC_MAGIC		"IRONRC02"
#define WAL_VERSION		2U
#define WAL_RESERVE_SECTORS	2048U
#define WAL_HEADER_SECTORS	2U
#define WAL_REC_SECTORS		2U
#define WAL_MAX_RECORDS		((WAL_RESERVE_SECTORS - WAL_HEADER_SECTORS) / \
				 WAL_REC_SECTORS)
#define WAL_HEADER_SIZE		512U
#define WAL_HEADER_CRC_LEN	72U
#define WAL_HEADER_CRC_OFF	72U

struct wal_disk_header {
	char magic[8];
	u32 version;
	u32 header_size;
	u64 journal_lba;
	u32 journal_sectors;
	u32 active;
	u64 seq;
	u32 count;
	u32 record_sectors;
	u64 data_start;
	u64 data_end;
	u64 stamp;
	u32 crc;
	u8 pad[WAL_HEADER_SIZE - 76];
} __attribute__((packed));

struct wal_volume {
	u64 journal_lba;
	u64 data_start;
	u64 data_end;
	u64 seq;
	u64 stamp;
	u32 count;
	u32 written;
	u32 recovered;
	int ready;
	int active;
	u64 logged_lba[WAL_MAX_RECORDS];
};

int wal_mount(struct wal_volume *wal, u64 journal_lba, u64 data_start);
int wal_format(struct wal_volume *wal, u64 journal_lba, u64 data_start);
int wal_ready(const struct wal_volume *wal);
int wal_begin(struct wal_volume *wal);
int wal_commit(struct wal_volume *wal);
int wal_abort(struct wal_volume *wal);
int wal_write_sector(struct wal_volume *wal, u64 lba, const void *data);
int wal_read_sector(struct wal_volume *wal, u64 lba, void *data);
u32 wal_generation(const struct wal_volume *wal);
u32 wal_recovered(const struct wal_volume *wal);

#endif /* _IRONOS_WAL_H */