/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Write-ahead log for the FAT32 data volume.  The last WAL_RESERVE_SECTORS
 * of the disk are outside the BPB volume.  Every FAT sector is logged with
 * its old contents and flushed before the target sector is changed, so a
 * power loss either rolls the transaction back or leaves it committed.
 */
#include <kernel/block.h>
#include <kernel/crc32.h>
#include <kernel/printk.h>
#include <kernel/string.h>
#include <kernel/types.h>
#include <kernel/wal.h>

#define WAL_MAGIC	"IRONWAL1"
#define WAL_REC_MAGIC	"IRONRC01"
#define WAL_VERSION	1
#define WAL_REC_SECTORS	2
#define WAL_MAX_RECORDS	((WAL_RESERVE_SECTORS - 1) / WAL_REC_SECTORS)

struct wal_header {
	char magic[8];
	u32 version;
	u32 header_size;
	u64 journal_lba;
	u32 journal_sectors;
	u32 active;
	u64 seq;
	u32 count;
	u32 crc;
	u8 pad[512 - 48];
};

static u8 wal_buf[1024] __attribute__((aligned(16)));
static u8 wal_sector[512] __attribute__((aligned(16)));
static u64 wal_start_lba;
static u64 wal_journal_lba;
static u64 wal_seq;
static u32 wal_count;
static u32 wal_recovered_count;
static int wal_available;
static int wal_active;

static u32 header_crc(const struct wal_header *h)
{
	return crc32_buf(h, 44);
}

static int wal_read_header(struct wal_header *h)
{
	if (block_read(wal_start_lba, 1, h) < 0)
		return -1;
	return 0;
}

static int wal_write_header(struct wal_header *h)
{
	h->crc = header_crc(h);
	if (block_write(wal_start_lba, 1, h) < 0)
		return -1;
	return block_flush();
}

static u32 record_crc(const u8 *rec)
{
	u8 tmp[1024];
	u32 crc;

	memcpy(tmp, rec, sizeof(tmp));
	memset(tmp + 24, 0, 4);
	crc = crc32_buf(tmp, sizeof(tmp));
	return crc;
}

static int wal_read_record(u32 index)
{
	if (index >= WAL_MAX_RECORDS)
		return -1;
	return block_read(wal_journal_lba + (u64)index * WAL_REC_SECTORS,
			  WAL_REC_SECTORS, wal_buf);
}

static int wal_write_record(u32 index)
{
	if (index >= WAL_MAX_RECORDS)
		return -1;
	if (block_write(wal_journal_lba + (u64)index * WAL_REC_SECTORS,
			WAL_REC_SECTORS, wal_buf) < 0)
		return -1;
	return block_flush();
}

static int wal_record_valid(const u8 *rec, u64 seq)
{
	u64 lba;
	u64 rseq;
	u32 crc;

	if (memcmp(rec, WAL_REC_MAGIC, 8))
		return 0;
	memcpy(&lba, rec + 8, 8);
	memcpy(&rseq, rec + 16, 8);
	memcpy(&crc, rec + 24, 4);
	if (rseq != seq || lba >= wal_start_lba)
		return 0;
	if (crc != record_crc(rec))
		return 0;
	return 1;
}

static int wal_log_sector(u64 lba, const void *data)
{
	u64 rseq = wal_seq;
	u64 old_lba;
	u32 crc;
	u32 i;

	if (wal_count >= WAL_MAX_RECORDS)
		return -1;

	/* If the same sector was already logged, the first old image is
	 * sufficient for rollback and the extra record is redundant. */
	for (i = 0; i < wal_count; i++) {
		if (wal_read_record(i) < 0)
			return -1;
		memcpy(&old_lba, wal_buf + 8, 8);
		if (old_lba == lba)
			return 0;
	}

	memset(wal_buf, 0, sizeof(wal_buf));
	memcpy(wal_buf, WAL_REC_MAGIC, 8);
	memcpy(wal_buf + 8, &lba, 8);
	memcpy(wal_buf + 16, &rseq, 8);

	if (block_read(lba, 1, wal_sector) < 0)
		return -1;
	memcpy(wal_buf + 28, wal_sector, 512);
	crc = record_crc(wal_buf);
	memcpy(wal_buf + 24, &crc, 4);

	if (wal_write_record(wal_count) < 0)
		return -1;
	wal_count++;
	(void)data;
	return 0;
}

static void wal_clear_active(void)
{
	struct wal_header h;

	if (wal_read_header(&h) < 0)
		return;
	h.active = 0;
	h.count = 0;
	(void)wal_write_header(&h);
}

static void wal_replay_rollback(void)
{
	struct wal_header h;
	u32 i;
	u64 lba;

	wal_recovered_count = 0;
	if (wal_read_header(&h) < 0)
		return;
	if (memcmp(h.magic, WAL_MAGIC, 8) || h.version != WAL_VERSION)
		return;
	if (!h.active)
		return;

	for (i = 0; i < WAL_MAX_RECORDS; i++) {
		if (wal_read_record(i) < 0)
			break;
		if (!wal_record_valid(wal_buf, h.seq))
			break;
		memcpy(&lba, wal_buf + 8, 8);
		if (block_write(lba, 1, wal_buf + 28) < 0)
			break;
		wal_recovered_count++;
	}

	(void)block_flush();
	wal_clear_active();
	printk("wal: rolled back %u sector(s) from generation %llu\n",
	       wal_recovered_count, (unsigned long long)h.seq);
}

int wal_init(void)
{
	struct wal_header h;
	u64 total;

	total = block_sectors();
	if (total < WAL_RESERVE_SECTORS + 64)
		return -1;

	wal_start_lba = total - WAL_RESERVE_SECTORS;
	wal_journal_lba = wal_start_lba + 1;

	if (wal_read_header(&h) < 0)
		return -1;
	if (memcmp(h.magic, WAL_MAGIC, 8) || h.version != WAL_VERSION ||
	    h.header_size != 512 || h.journal_lba != wal_journal_lba ||
	    h.journal_sectors != WAL_MAX_RECORDS * WAL_REC_SECTORS ||
	    h.crc != header_crc(&h)) {
		wal_available = 0;
		printk("wal: no journal superblock at LBA %llu\n",
		       (unsigned long long)wal_start_lba);
		return -1;
	}

	wal_available = 1;
	wal_seq = h.seq;
	wal_count = 0;
	wal_active = 0;
	wal_recovered_count = 0;

	printk("wal: journal %u sectors at LBA %llu, generation %llu\n",
	       (unsigned int)(WAL_MAX_RECORDS * WAL_REC_SECTORS),
	       (unsigned long long)wal_journal_lba,
	       (unsigned long long)wal_seq);

	wal_replay_rollback();
	return 0;
}

int wal_ready(void)
{
	return wal_available;
}

int wal_begin(void)
{
	struct wal_header h;

	if (!wal_available)
		return -1;
	if (wal_active)
		return 0;

	if (wal_read_header(&h) < 0)
		return -1;
	h.seq++;
	h.active = 1;
	h.count = 0;
	wal_seq = h.seq;
	wal_count = 0;
	if (wal_write_header(&h) < 0)
		return -1;
	wal_active = 1;
	return 1;
}

int wal_commit(void)
{
	struct wal_header h;

	if (!wal_available || !wal_active)
		return 0;
	if (wal_read_header(&h) < 0)
		return -1;
	h.active = 0;
	h.count = wal_count;
	if (wal_write_header(&h) < 0)
		return -1;
	wal_active = 0;
	return block_flush();
}

int wal_abort(void)
{
	u32 i;
	u64 lba;

	if (!wal_available || !wal_active)
		return 0;

	for (i = 0; i < wal_count; i++) {
		if (wal_read_record(i) < 0)
			break;
		if (!wal_record_valid(wal_buf, wal_seq))
			break;
		memcpy(&lba, wal_buf + 8, 8);
		if (block_write(lba, 1, wal_buf + 28) < 0)
			break;
	}
	(void)block_flush();
	wal_active = 0;
	wal_clear_active();
	return 0;
}

int wal_write_sector(u64 lba, const void *data)
{
	if (!wal_available || !wal_active || lba >= wal_start_lba)
		return block_write(lba, 1, data);

	if (wal_log_sector(lba, data) < 0)
		return -1;
	return block_write(lba, 1, data);
}

u32 wal_generation(void)
{
	return (u32)wal_seq;
}

u32 wal_recovered(void)
{
	return wal_recovered_count;
}
