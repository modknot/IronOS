/* SPDX-License-Identifier: GPL-2.0 */
#include <kernel/block.h>
#include <kernel/crc32.h>
#include <kernel/errno.h>
#include <kernel/string.h>
#include <kernel/types.h>
#include <kernel/wal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

#define TEST_SECTORS 4096U
#define TEST_DATA_START 16U
#define TEST_JOURNAL_LBA 2048U

static u8 disk_image[TEST_SECTORS * BLOCK_SECTOR_SIZE];
static int read_calls;
static int write_calls;
static int flush_calls;

void printk(const char *fmt, ...)
{
	(void)fmt;
}

int block_read(u64 lba, u32 count, void *buffer)
{
	if (lba + count > TEST_SECTORS)
		return -1;
	memcpy(buffer, disk_image + lba * BLOCK_SECTOR_SIZE,
	       (size_t)count * BLOCK_SECTOR_SIZE);
	read_calls++;
	return 0;
}

int block_write(u64 lba, u32 count, const void *buffer)
{
	if (lba + count > TEST_SECTORS)
		return -1;
	memcpy(disk_image + lba * BLOCK_SECTOR_SIZE, buffer,
	       (size_t)count * BLOCK_SECTOR_SIZE);
	write_calls++;
	return 0;
}

int block_flush(void)
{
	flush_calls++;
	return 0;
}

u64 block_sectors(void)
{
	return TEST_SECTORS;
}

static void die(const char *msg)
{
	fprintf(stderr, "wal_test: %s\n", msg);
	exit(1);
}

#define CHECK(cond) do { if (!(cond)) die(#cond); } while (0)

static void format_journal(void)
{
	struct wal_disk_header header;

	memset(disk_image, 0, sizeof(disk_image));
	memset(&header, 0, sizeof(header));
	memcpy(header.magic, WAL_MAGIC, 8);
	header.version = WAL_VERSION;
	header.header_size = WAL_HEADER_SIZE;
	header.journal_lba = TEST_JOURNAL_LBA;
	header.journal_sectors = WAL_MAX_RECORDS * WAL_REC_SECTORS;
	header.active = 0;
	header.seq = 1;
	header.count = 0;
	header.record_sectors = WAL_REC_SECTORS;
	header.data_start = TEST_DATA_START;
	header.data_end = TEST_JOURNAL_LBA;
	header.stamp = 1;
	header.crc = crc32_buf(&header, WAL_HEADER_CRC_LEN);
	memcpy(disk_image + TEST_JOURNAL_LBA * BLOCK_SECTOR_SIZE,
	       &header, sizeof(header));
	memcpy(disk_image + (TEST_JOURNAL_LBA + 1) * BLOCK_SECTOR_SIZE,
	       &header, sizeof(header));
}

static void fill_sector(u64 lba, u8 value)
{
	memset(disk_image + lba * BLOCK_SECTOR_SIZE, value, BLOCK_SECTOR_SIZE);
}

static int sector_is(u64 lba, u8 value)
{
	u64 i;

	for (i = 0; i < BLOCK_SECTOR_SIZE; i++) {
		if (disk_image[lba * BLOCK_SECTOR_SIZE + i] != value)
			return 0;
	}
	return 1;
}

static void test_mount_and_rollback(void)
{
	struct wal_volume wal;
	u8 data[BLOCK_SECTOR_SIZE];
	u32 recovered;

	format_journal();
	fill_sector(20, 0xAA);
	fill_sector(21, 0xBB);
	fill_sector(22, 0xCC);
	CHECK(wal_mount(&wal, TEST_JOURNAL_LBA, TEST_DATA_START) == 0);
	CHECK(wal_ready(&wal));
	CHECK(wal_generation(&wal) == 1);
	CHECK(wal_recovered(&wal) == 0);

	CHECK(wal_begin(&wal) == 1);
	CHECK(wal_begin(&wal) == 0);
	memset(data, 0x11, sizeof(data));
	CHECK(wal_write_sector(&wal, 20, data) == 0);
	CHECK(wal_write_sector(&wal, 20, data) == 0);
	memset(data, 0x22, sizeof(data));
	CHECK(wal_write_sector(&wal, 21, data) == 0);
	/* A write before the data region must bypass the journal. */
	memset(data, 0x33, sizeof(data));
	CHECK(wal_write_sector(&wal, 8, data) == 0);
	CHECK(wal_read_sector(&wal, 20, data) == 0);
	CHECK(data[0] == 0x11);
	CHECK(wal_read_sector(&wal, 21, data) == 0);
	CHECK(data[0] == 0x22);
	CHECK(sector_is(8, 0x33));
	/* Staged writes are not on disk before their batch is flushed. */
	CHECK(sector_is(20, 0xAA));
	CHECK(sector_is(21, 0xBB));

	/* Power loss with only staged records leaves the volume untouched. */
	CHECK(wal_mount(&wal, TEST_JOURNAL_LBA, TEST_DATA_START) == 0);
	recovered = wal_recovered(&wal);
	CHECK(recovered == 0);
	CHECK(sector_is(20, 0xAA));
	CHECK(sector_is(21, 0xBB));
	CHECK(sector_is(22, 0xCC));
	CHECK(sector_is(8, 0x33));

	/* Recovered journal clears itself so a second mount is quiet. */
	CHECK(wal_mount(&wal, TEST_JOURNAL_LBA, TEST_DATA_START) == 0);
	CHECK(wal_recovered(&wal) == 0);
	CHECK(sector_is(20, 0xAA));
}

static void test_commit_survives_reboot(void)
{
	struct wal_volume wal;
	u8 data[BLOCK_SECTOR_SIZE];

	format_journal();
	fill_sector(20, 0x44);
	CHECK(wal_mount(&wal, TEST_JOURNAL_LBA, TEST_DATA_START) == 0);
	CHECK(wal_begin(&wal) == 1);
	memset(data, 0x55, sizeof(data));
	CHECK(wal_write_sector(&wal, 20, data) == 0);
	CHECK(wal_write_sector(&wal, 20, data) == 0);
	CHECK(wal_commit(&wal) == 0);
	CHECK(sector_is(20, 0x55));

	CHECK(wal_mount(&wal, TEST_JOURNAL_LBA, TEST_DATA_START) == 0);
	CHECK(wal_recovered(&wal) == 0);
	CHECK(sector_is(20, 0x55));
	CHECK(wal_generation(&wal) == 2);
}

static void test_abort(void)
{
	struct wal_volume wal;
	u8 data[BLOCK_SECTOR_SIZE];

	format_journal();
	fill_sector(30, 0x66);
	CHECK(wal_mount(&wal, TEST_JOURNAL_LBA, TEST_DATA_START) == 0);
	CHECK(wal_begin(&wal) == 1);
	memset(data, 0x77, sizeof(data));
	CHECK(wal_write_sector(&wal, 30, data) == 0);
	CHECK(wal_abort(&wal) == 0);
	CHECK(sector_is(30, 0x66));
	CHECK(wal_recovered(&wal) == 0);
	CHECK(wal_mount(&wal, TEST_JOURNAL_LBA, TEST_DATA_START) == 0);
	CHECK(wal_recovered(&wal) == 0);
	CHECK(sector_is(30, 0x66));
}


static void test_rollback_durable_batch(void)
{
	struct wal_volume wal;
	u8 data[BLOCK_SECTOR_SIZE];
	u64 lba;

	format_journal();
	for (lba = 100; lba < 130; lba++)
		fill_sector(lba, 0x5A);
	CHECK(wal_mount(&wal, TEST_JOURNAL_LBA, TEST_DATA_START) == 0);
	CHECK(wal_begin(&wal) == 1);
	for (lba = 100; lba < 117; lba++) {
		memset(data, (int)(0x70 + (lba - 100)), sizeof(data));
		CHECK(wal_write_sector(&wal, lba, data) == 0);
	}
	/* The first 16-entry batch reached disk, the 17th is still staged. */
	CHECK(sector_is(100, 0x70));
	CHECK(sector_is(115, 0x7F));
	CHECK(sector_is(116, 0x5A));
	CHECK(wal_read_sector(&wal, 116, data) == 0);
	CHECK(data[0] == (u8)(0x70 + 16));

	CHECK(wal_mount(&wal, TEST_JOURNAL_LBA, TEST_DATA_START) == 0);
	CHECK(wal_recovered(&wal) == 16);
	CHECK(sector_is(100, 0x5A));
	CHECK(sector_is(115, 0x5A));
	CHECK(sector_is(116, 0x5A));
}

static void test_batch_commit_flush_count(void)
{
	struct wal_volume wal;
	u8 data[BLOCK_SECTOR_SIZE];
	u64 lba;
	int before;

	format_journal();
	for (lba = 200; lba < 220; lba++)
		fill_sector(lba, 0x33);
	CHECK(wal_mount(&wal, TEST_JOURNAL_LBA, TEST_DATA_START) == 0);
	before = flush_calls;
	CHECK(wal_begin(&wal) == 1);
	for (lba = 200; lba < 217; lba++) {
		memset(data, (int)(0x20 + (lba - 200)), sizeof(data));
		CHECK(wal_write_sector(&wal, lba, data) == 0);
	}
	CHECK(wal_commit(&wal) == 0);
	/* begin header, two record batch flushes, commit header */
	CHECK(flush_calls - before == 4);
	CHECK(sector_is(200, 0x20));
	CHECK(sector_is(216, 0x30));
}

static void test_torn_header(void)
{
	struct wal_volume wal;

	format_journal();
	CHECK(wal_mount(&wal, TEST_JOURNAL_LBA, TEST_DATA_START) == 0);
	CHECK(wal_begin(&wal) == 1);
	CHECK(wal_commit(&wal) == 0);
	/* Destroy copy A: copy B still carries the committed generation. */
	memset(disk_image + TEST_JOURNAL_LBA * BLOCK_SECTOR_SIZE, 0,
	       BLOCK_SECTOR_SIZE);
	CHECK(wal_mount(&wal, TEST_JOURNAL_LBA, TEST_DATA_START) == 0);
	CHECK(wal_ready(&wal));
	CHECK(wal_generation(&wal) == 2);
	/* Destroy copy B as well: mount must reject the journal cleanly. */
	memset(disk_image + (TEST_JOURNAL_LBA + 1) * BLOCK_SECTOR_SIZE, 0,
	       BLOCK_SECTOR_SIZE);
	CHECK(wal_mount(&wal, TEST_JOURNAL_LBA, TEST_DATA_START) == -ENOENT);
	CHECK(!wal_ready(&wal));
}

static void test_geometry_limits(void)
{
	struct wal_volume wal;

	format_journal();
	CHECK(wal_mount(&wal, TEST_DATA_START - 1, TEST_DATA_START) ==
	      -EINVAL);
	CHECK(wal_mount(&wal, TEST_SECTORS - 16, TEST_DATA_START) == -EINVAL);
	CHECK(wal_mount(&wal, TEST_JOURNAL_LBA, TEST_JOURNAL_LBA + 1) ==
	      -EINVAL);
}

int main(void)
{
	test_mount_and_rollback();
	test_commit_survives_reboot();
	test_abort();
	test_rollback_durable_batch();
	test_batch_commit_flush_count();
	test_torn_header();
	test_geometry_limits();
	printf("wal_test: PASS (reads=%d writes=%d)\n", read_calls,
	       write_calls);
	return 0;
}