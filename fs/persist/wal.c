/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Undo journal stored in the reserved tail of an ext2 volume.  Old sector
 * images are staged in batches; a batch is flushed before its target sectors
 * change.  Headers are duplicated so a torn header write leaves one valid
 * copy with a usable generation and stamp.
 */
#include <kernel/block.h>
#include <kernel/crc32.h>
#include <kernel/errno.h>
#include <kernel/printk.h>
#include <kernel/string.h>
#include <kernel/types.h>
#include <kernel/wal.h>

#define WAL_BATCH_SECTORS 16U

static u8 wal_batch_records[WAL_BATCH_SECTORS * WAL_REC_SECTORS *
			    BLOCK_SECTOR_SIZE] __attribute__((aligned(16)));
static u8 wal_batch_data[WAL_BATCH_SECTORS * BLOCK_SECTOR_SIZE]
	__attribute__((aligned(16)));
static u64 wal_batch_lba[WAL_BATCH_SECTORS];
static u32 wal_batch_count;
static struct wal_volume *wal_batch_owner;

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
			  WAL_REC_SECTORS, wal_batch_records);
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

static int flush_batch(struct wal_volume *wal)
{
	u32 i;

	if (!wal_batch_count)
		return 0;
	if (wal != wal_batch_owner)
		return -EIO;

	if (block_write(wal->journal_lba + WAL_HEADER_SECTORS +
			(u64)wal->written * WAL_REC_SECTORS,
			wal_batch_count * WAL_REC_SECTORS,
			wal_batch_records) < 0)
		return -EIO;
	/* All original sector images must reach the journal before the
	 * overwritten data sectors can hit the volume. */
	if (block_flush() < 0)
		return -EIO;
	for (i = 0; i < wal_batch_count; i++) {
		if (block_write(wal_batch_lba[i], 1,
				wal_batch_data + (size_t)i * BLOCK_SECTOR_SIZE) < 0)
			return -EIO;
	}
	wal->written += wal_batch_count;
	wal_batch_count = 0;
	wal_batch_owner = 0;
	return 0;
}

static int batch_find(const struct wal_volume *wal, u64 lba)
{
	u32 i;

	if (!wal || !wal->active || wal != wal_batch_owner)
		return -1;
	for (i = 0; i < wal_batch_count; i++) {
		if (wal_batch_lba[i] == lba)
			return (int)i;
	}
	return -1;
}

static int log_sector(struct wal_volume *wal, u64 lba, const void *data)
{
	u64 record_seq = wal->seq;
	u8 *record;
	u8 old[BLOCK_SECTOR_SIZE];
	u32 crc;
	u32 i;
	u32 pending;

	for (i = 0; i < wal->count; i++) {
		if (wal->logged_lba[i] == lba)
			return 0;
	}
	if (wal->count >= WAL_MAX_RECORDS)
		return -ENOSPC;

	if (wal_batch_owner && wal_batch_owner != wal) {
		if (flush_batch(wal_batch_owner) < 0)
			return -EIO;
	}
	if (!wal_batch_owner)
		wal_batch_owner = wal;

	pending = wal_batch_count;
	if (pending >= WAL_BATCH_SECTORS)
		return -EIO;
	if (block_read(lba, 1, old) < 0)
		return -EIO;

	record = wal_batch_records +
		 (size_t)pending * WAL_REC_SECTORS * BLOCK_SECTOR_SIZE;
	memset(record, 0, WAL_REC_SECTORS * BLOCK_SECTOR_SIZE);
	memcpy(record, WAL_REC_MAGIC, 8);
	memcpy(record + 8, &lba, 8);
	memcpy(record + 16, &record_seq, 8);
	memcpy(record + 28, old, BLOCK_SECTOR_SIZE);
	crc = record_crc(record);
	memcpy(record + 24, &crc, 4);

	wal_batch_lba[pending] = lba;
	memcpy(wal_batch_data + (size_t)pending * BLOCK_SECTOR_SIZE,
	       data, BLOCK_SECTOR_SIZE);
	wal_batch_count++;
	wal->logged_lba[wal->count++] = lba;
	if (wal_batch_count >= WAL_BATCH_SECTORS)
		return flush_batch(wal);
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
		if (!record_valid(wal, wal_batch_records, seq))
			break;
		memcpy(&lba, wal_batch_records + 8, 8);
		if (block_write(lba, 1, wal_batch_records + 28) < 0)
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
	wal->written = 0;
	wal->recovered = 0;
	wal->ready = 1;
	wal->active = 0;
	if (wal_batch_owner == wal) {
		wal_batch_owner = 0;
		wal_batch_count = 0;
	}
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
	wal->written = 0;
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
	wal->written = 0;
	wal_batch_owner = 0;
	wal_batch_count = 0;
	wal->active = 1;
	return 1;
}

int wal_commit(struct wal_volume *wal)
{
	u32 count;

	if (!wal || !wal->ready || !wal->active)
		return 0;
	if (wal != wal_batch_owner && wal_batch_owner) {
		if (flush_batch(wal_batch_owner) < 0)
			return -1;
	}
	if (flush_batch(wal) < 0)
		return -1;
	count = wal->count;
	if (write_header_copy(wal, wal->seq, wal->stamp + 1, count, 0) < 0)
		return -1;
	wal->stamp++;
	wal->count = 0;
	wal->written = 0;
	wal->active = 0;
	return 0;
}

int wal_abort(struct wal_volume *wal)
{
	u32 recovered;

	if (!wal || !wal->ready || !wal->active)
		return 0;
	if (wal_batch_owner == wal) {
		wal_batch_owner = 0;
		wal_batch_count = 0;
	}
	recovered = rollback_records(wal, wal->seq);
	wal->recovered += recovered;
	wal->stamp++;
	if (write_header_copy(wal, wal->seq, wal->stamp, 0, 0) < 0)
		return -1;
	wal->count = 0;
	wal->written = 0;
	wal->active = 0;
	return 0;
}

int wal_read_sector(struct wal_volume *wal, u64 lba, void *data)
{
	int slot = batch_find(wal, lba);

	if (slot >= 0) {
		memcpy(data, wal_batch_data + (size_t)slot * BLOCK_SECTOR_SIZE,
		       BLOCK_SECTOR_SIZE);
		return 0;
	}
	return block_read(lba, 1, data);
}

int wal_write_sector(struct wal_volume *wal, u64 lba, const void *data)
{
	u32 i;
	int slot;

	if (!wal || !wal->ready || !wal->active ||
	    lba < wal->data_start || lba >= wal->data_end)
		return block_write(lba, 1, data);
	slot = batch_find(wal, lba);
	if (slot >= 0) {
		memcpy(wal_batch_data + (size_t)slot * BLOCK_SECTOR_SIZE,
		       data, BLOCK_SECTOR_SIZE);
		return 0;
	}
	for (i = 0; i < wal->count; i++) {
		if (wal->logged_lba[i] != lba)
			continue;
		/* The original image is already durable in the journal. */
		return block_write(lba, 1, data);
	}
	if (log_sector(wal, lba, data) < 0)
		return -1;
	return 0;
}

u32 wal_generation(const struct wal_volume *wal)
{
	return wal && wal->ready ? (u32)wal->seq : 0;
}

u32 wal_recovered(const struct wal_volume *wal)
{
	return wal && wal->ready ? wal->recovered : 0;
}