/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Undo journal stored in the reserved tail of an ext2 volume.  A sector's
 * old image is written to the journal and flushed before the target sector
 * changes; an interrupted transaction is rolled back when the volume is
 * mounted.  Headers are duplicated so a torn header write still leaves one
 * valid copy with a usable generation and stamp.
 */
#include <kernel/block.h>
#include <kernel/crc32.h>
#include <kernel/errno.h>
#include <kernel/printk.h>
#include <kernel/string.h>
#include <kernel/types.h>
#include <kernel/wal.h>

static u8 wal_record_buf[WAL_REC_SECTORS * BLOCK_SECTOR_SIZE]
	__attribute__((aligned(16)));
static u8 wal_sector_buf[BLOCK_SECTOR_SIZE] __attribute__((aligned(16)));

static u32 header_crc(const struct wal_disk_header *header)
{
	return crc32_buf(header, WAL_HEADER_CRC_LEN);
}

static int header_valid(const struct wal_disk_header *header, u64 journal_lba,
			u64 data_start)
{
	if (memcmp(header->magic, WAL_MAGIC, 8) ||
	    header->version != WAL_VERSION ||
	    header->header_size != WAL_HEADER_SIZE ||
	    header->journal_lba != journal_lba ||
	    header->journal_sectors != WAL_MAX_RECORDS * WAL_REC_SECTORS ||
	    header->record_sectors != WAL_REC_SECTORS ||
	    header->data_start != data_start ||
	    header->data_end != journal_lba)
		return 0;
	return header->crc == header_crc(header);
}

static void fill_header(struct wal_disk_header *header, u64 journal_lba,
			u64 data_start, u64 data_end, u64 seq, u64 stamp,
			u32 count, u32 active)
{
	memset(header, 0, sizeof(*header));
	memcpy(header->magic, WAL_MAGIC, 8);
	header->version = WAL_VERSION;
	header->header_size = WAL_HEADER_SIZE;
	header->journal_lba = journal_lba;
	header->journal_sectors = WAL_MAX_RECORDS * WAL_REC_SECTORS;
	header->active = active;
	header->seq = seq;
	header->count = count;
	header->record_sectors = WAL_REC_SECTORS;
	header->data_start = data_start;
	header->data_end = data_end;
	header->stamp = stamp;
	header->crc = header_crc(header);
}

static int write_header_copy(const struct wal_volume *wal, u64 seq, u64 stamp,
			     u32 count, u32 active)
{
	struct wal_disk_header header;

	fill_header(&header, wal->journal_lba, wal->data_start, wal->data_end,
		    seq, stamp, count, active);
	/* Write the backup first; if power fails mid-update the other copy
	 * still carries either the previous or the new committed state. */
	if (block_write(wal->journal_lba + 1, 1, &header) < 0)
		return -1;
	if (block_write(wal->journal_lba, 1, &header) < 0)
		return -1;
	return block_flush();
}

static int read_header_pair(const struct wal_volume *wal,
			    struct wal_disk_header *chosen)
{
	u8 buffer[2 * BLOCK_SECTOR_SIZE];
	struct wal_disk_header first;
	struct wal_disk_header second;
	int first_ok;
	int second_ok;

	if (block_read(wal->journal_lba, 2, buffer) < 0)
		return -1;
	memcpy(&first, buffer, sizeof(first));
	memcpy(&second, buffer + BLOCK_SECTOR_SIZE, sizeof(second));
	first_ok = header_valid(&first, wal->journal_lba, wal->data_start);
	second_ok = header_valid(&second, wal->journal_lba, wal->data_start);
	if (!first_ok && !second_ok)
		return -1;
	if (first_ok && second_ok) {
		if (second.stamp > first.stamp ||
		    (second.stamp == first.stamp && second.seq > first.seq))
			*chosen = second;
		else
			*chosen = first;
	} else if (first_ok) {
		*chosen = first;
	} else {
		*chosen = second;
	}
	return 0;
}

static u32 record_crc(u8 *record)
{
	memcpy(record + 24, (const u32[1]){ 0 }, 4);
	return crc32_buf(record, WAL_REC_SECTORS * BLOCK_SECTOR_SIZE);
}

static int read_record(const struct wal_volume *wal, u32 index)
{
	if (index >= WAL_MAX_RECORDS)
		return -1;
	return block_read(wal->journal_lba + WAL_HEADER_SECTORS +
			  (u64)index * WAL_REC_SECTORS,
			  WAL_REC_SECTORS, wal_record_buf);
}

static int write_record(const struct wal_volume *wal, u32 index)
{
	if (index >= WAL_MAX_RECORDS)
		return -1;
	if (block_write(wal->journal_lba + WAL_HEADER_SECTORS +
			(u64)index * WAL_REC_SECTORS,
			WAL_REC_SECTORS, wal_record_buf) < 0)
		return -1;
	return block_flush();
}

static int record_valid(const struct wal_volume *wal, u8 *record,
			u64 seq)
{
	u64 lba;
	u64 record_seq;
	u32 crc;

	if (memcmp(record, WAL_REC_MAGIC, 8))
		return 0;
	memcpy(&lba, record + 8, 8);
	memcpy(&record_seq, record + 16, 8);
	memcpy(&crc, record + 24, 4);
	if (record_seq != seq || lba < wal->data_start || lba >= wal->data_end)
		return 0;
	return crc == record_crc(record);
}

static int log_sector(struct wal_volume *wal, u64 lba)
{
	u64 record_seq = wal->seq;
	u64 old_lba;
	u32 crc;
	u32 i;

	if (wal->count >= WAL_MAX_RECORDS)
		return -ENOSPC;
	for (i = 0; i < wal->count; i++) {
		if (read_record(wal, i) < 0)
			return -EIO;
		if (!record_valid(wal, wal_record_buf, record_seq)) {
			/* A record from an incomplete transaction must not hide
			 * the original image for this one. */
			continue;
		}
		memcpy(&old_lba, wal_record_buf + 8, 8);
		if (old_lba == lba)
			return 0;
	}

	memset(wal_record_buf, 0, WAL_REC_SECTORS * BLOCK_SECTOR_SIZE);
	memcpy(wal_record_buf, WAL_REC_MAGIC, 8);
	memcpy(wal_record_buf + 8, &lba, 8);
	memcpy(wal_record_buf + 16, &record_seq, 8);
	if (block_read(lba, 1, wal_sector_buf) < 0)
		return -EIO;
	memcpy(wal_record_buf + 28, wal_sector_buf, BLOCK_SECTOR_SIZE);
	crc = record_crc(wal_record_buf);
	memcpy(wal_record_buf + 24, &crc, 4);
	if (write_record(wal, wal->count) < 0)
		return -EIO;
	wal->count++;
	return 0;
}

static u32 rollback_records(const struct wal_volume *wal, u64 seq)
{
	u32 i;
	u32 count = 0;
	u64 lba;

	for (i = 0; i < WAL_MAX_RECORDS; i++) {
		if (read_record(wal, i) < 0)
			break;
		if (!record_valid(wal, wal_record_buf, seq))
			break;
		memcpy(&lba, wal_record_buf + 8, 8);
		if (block_write(lba, 1, wal_record_buf + 28) < 0)
			break;
		count++;
	}
	(void)block_flush();
	return count;
}

int wal_mount(struct wal_volume *wal, u64 journal_lba, u64 data_start)
{
	struct wal_disk_header header;
	u64 total = block_sectors();
	u32 recovered = 0;

	memset(wal, 0, sizeof(*wal));
	if (journal_lba < data_start || journal_lba >= total ||
	    total - journal_lba < WAL_RESERVE_SECTORS)
		return -EINVAL;
	wal->journal_lba = journal_lba;
	wal->data_start = data_start;
	wal->data_end = journal_lba;
	if (read_header_pair(wal, &header) < 0)
		return -ENOENT;

	wal->seq = header.seq;
	wal->stamp = header.stamp;
	wal->count = 0;
	wal->recovered = 0;
	wal->ready = 1;
	wal->active = 0;
	printk("wal: journal %u sectors at LBA %llu, generation %llu\n",
	       (unsigned int)(WAL_MAX_RECORDS * WAL_REC_SECTORS),
	       (unsigned long long)wal->journal_lba,
	       (unsigned long long)wal->seq);

	if (header.active) {
		recovered = rollback_records(wal, header.seq);
		wal->stamp++;
		if (write_header_copy(wal, wal->seq, wal->stamp, 0, 0) < 0)
			printk("wal: could not clear active journal\n");
		wal->recovered = recovered;
		printk("wal: rolled back %u sector(s) from generation %llu\n",
		       recovered, (unsigned long long)header.seq);
	}
	return 0;
}

int wal_format(struct wal_volume *wal, u64 journal_lba, u64 data_start)
{
	u64 total = block_sectors();

	memset(wal, 0, sizeof(*wal));
	if (journal_lba < data_start || journal_lba >= total ||
	    total - journal_lba < WAL_RESERVE_SECTORS)
		return -EINVAL;
	wal->journal_lba = journal_lba;
	wal->data_start = data_start;
	wal->data_end = journal_lba;
	wal->seq = 0;
	wal->stamp = 0;
	wal->count = 0;
	wal->ready = 1;
	if (write_header_copy(wal, 1, 1, 0, 0) < 0) {
		wal->ready = 0;
		return -EIO;
	}
	wal->seq = 1;
	wal->stamp = 1;
	printk("wal: formatted journal at LBA %llu\n",
	       (unsigned long long)journal_lba);
	return 0;
}

int wal_ready(const struct wal_volume *wal)
{
	return wal && wal->ready;
}

int wal_begin(struct wal_volume *wal)
{
	if (!wal || !wal->ready)
		return -1;
	if (wal->active)
		return 0;
	if (write_header_copy(wal, wal->seq + 1, wal->stamp + 1, 0, 1) < 0)
		return -1;
	wal->seq++;
	wal->stamp++;
	wal->count = 0;
	wal->active = 1;
	return 1;
}

int wal_commit(struct wal_volume *wal)
{
	u32 count;

	if (!wal || !wal->ready || !wal->active)
		return 0;
	count = wal->count;
	if (write_header_copy(wal, wal->seq, wal->stamp + 1, count, 0) < 0)
		return -1;
	wal->stamp++;
	wal->count = 0;
	wal->active = 0;
	return 0;
}

int wal_abort(struct wal_volume *wal)
{
	u32 recovered;

	if (!wal || !wal->ready || !wal->active)
		return 0;
	recovered = rollback_records(wal, wal->seq);
	wal->recovered += recovered;
	wal->stamp++;
	if (write_header_copy(wal, wal->seq, wal->stamp, 0, 0) < 0)
		return -1;
	wal->count = 0;
	wal->active = 0;
	return 0;
}

int wal_write_sector(struct wal_volume *wal, u64 lba, const void *data)
{
	if (!wal || !wal->ready || !wal->active ||
	    lba < wal->data_start || lba >= wal->data_end)
		return block_write(lba, 1, data);
	if (log_sector(wal, lba) < 0)
		return -1;
	return block_write(lba, 1, data);
}

u32 wal_generation(const struct wal_volume *wal)
{
	return wal && wal->ready ? (u32)wal->seq : 0;
}

u32 wal_recovered(const struct wal_volume *wal)
{
	return wal && wal->ready ? wal->recovered : 0;
}