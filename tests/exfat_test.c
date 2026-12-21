/* SPDX-License-Identifier: GPL-2.0 */
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>

#include <kernel/block.h>
#include <kernel/exfat.h>
#include <kernel/partition.h>
#include <kernel/rtc.h>

#include "../fs/exfat/exfat-priv.h"

#define IMG_SECTORS 153
#define IMG_BYTES (IMG_SECTORS * 512)

static u8 *disk;
static int fails;
static int checks;

static void check(int cond, const char *what)
{
	checks++;
	if (!cond) {
		fails++;
		printf("exfat_test: FAIL %s\n", what);
	}
}

int printk(const char *fmt, ...)
{
	(void)fmt;
	return 0;
}

void *rust_kmalloc(size_t size)
{
	return malloc(size);
}

void *rust_kzalloc(size_t size)
{
	return calloc(1, size);
}

void rust_kfree(const void *ptr)
{
	free((void *)ptr);
}

void exfat_vfs_init(void)
{
}

int rtc_read(struct rtc_time *out)
{
	(void)out;
	return -1;
}

static const struct partition_info test_part = {
	.used = 1, .scheme = 1, .index = 1, .start_lba = 0,
	.sectors = IMG_SECTORS, .fs = PART_FS_EXFAT,
};

int part_count(void)
{
	return 1;
}

const struct partition_info *part_get(int index)
{
	return index == 0 ? &test_part : NULL;
}

int block_ready(void)
{
	return 1;
}

int block_read(u64 lba, u32 count, void *buf)
{
	if (lba + count > IMG_SECTORS)
		return -1;
	memcpy(buf, disk + lba * 512, (size_t)count * 512);
	return 0;
}

int block_write(u64 lba, u32 count, const void *buf)
{
	if (lba + count > IMG_SECTORS)
		return -1;
	memcpy(disk + lba * 512, buf, (size_t)count * 512);
	return 0;
}

int block_flush(void)
{
	return 0;
}

static void put16(u8 *p, u16 v)
{
	p[0] = (u8)v;
	p[1] = (u8)(v >> 8);
}

static void put32(u8 *p, u32 v)
{
	p[0] = (u8)v;
	p[1] = (u8)(v >> 8);
	p[2] = (u8)(v >> 16);
	p[3] = (u8)(v >> 24);
}

static void put64(u8 *p, u64 v)
{
	put32(p, (u32)v);
	put32(p + 4, (u32)(v >> 32));
}

static void make_image(void)
{
	u8 boot[512];
	u8 dir[512];
	u8 fat[512];
	u8 bitmap[512];
	u8 fileentry[3 * 32];
	u16 name[9];
	u16 sum = 0;
	int i, j;

	disk = calloc(1, IMG_BYTES);
	check(disk != NULL, "alloc image");
	memset(boot, 0, sizeof(boot));
	boot[0] = 0xeb;
	boot[1] = 0x76;
	boot[2] = 0x90;
	memcpy(boot + 3, "EXFAT   ", 8);
	put16(boot + 104, 0x0100);
	boot[108] = 9;
	boot[109] = 0;
	boot[110] = 1;
	boot[111] = 0x80;
	put64(boot + 72, IMG_SECTORS);
	put32(boot + 80, 24);
	put32(boot + 84, 1);
	put32(boot + 88, 25);
	put32(boot + 92, 128);
	put32(boot + 96, 2);
	put32(boot + 100, 0x12345678);
	boot[510] = 0x55;
	boot[511] = 0xaa;
	memcpy(disk, boot, 512);

	memset(fat, 0, sizeof(fat));
	put32(fat + 0, 0xfffffff8);
	put32(fat + 4, 0xffffffff);
	put32(fat + 8, 0xffffffff);
	put32(fat + 12, 0xffffffff);
	put32(fat + 16, 0xffffffff);
	memcpy(disk + 24 * 512, fat, 512);

	bitmap[0] = 0x07;
	memcpy(disk + 26 * 512, bitmap, 512);
	memcpy(disk + 27 * 512, "hello exfat\n", 12);

	memset(dir, 0, sizeof(dir));
	dir[0] = 0x81;
	dir[1] = 1;
	put32(dir + 20, 3);
	put64(dir + 24, 16);
	memset(fileentry, 0, sizeof(fileentry));
	fileentry[0] = 0x85;
	fileentry[1] = 2;
	fileentry[4] = 0x20;
	fileentry[32 + 0] = 0xc0;
	fileentry[32 + 1] = 3;
	fileentry[32 + 3] = 9;
	put64(fileentry + 32 + 8, 12);
	put32(fileentry + 32 + 20, 4);
	put64(fileentry + 32 + 24, 12);
	for (i = 0; i < 9; i++)
		name[i] = (u16)"HELLO.TXT"[i];
	put16(fileentry + 32 + 4, exfat_hash_name(name, 9));
	fileentry[64 + 0] = 0xc1;
	for (i = 0; i < 9; i++)
		put16(fileentry + 64 + 2 + i * 2, name[i]);
	for (i = 0; i < 3; i++)
		for (j = 0; j < 32; j++) {
			if (i == 0 && (j == 2 || j == 3))
				continue;
			sum = (u16)(((sum & 1) ? 0x8000 : 0) + (sum >> 1));
			sum = (u16)(sum + fileentry[i * 32 + j]);
		}
	put16(fileentry + 2, sum);
	memcpy(dir + 32, fileentry, sizeof(fileentry));
	memcpy(disk + 25 * 512, dir, 512);
}

struct list_arg {
	int count;
	char names[8 * 32];
};

static int list_cb(const char *name, u64 size, u8 attr, void *arg)
{
	struct list_arg *la = arg;

	(void)size;
	(void)attr;
	if (la->count < 8)
		snprintf(la->names + la->count * 32, 32, "%s", name);
	la->count++;
	return 0;
}

int main(void)
{
	struct exfat_dirent de;
	char buf[64];
	struct list_arg la;
	const char *expect = "written data 123";
	u32 c;

	memset(&la, 0, sizeof(la));

	make_image();
	check(exfat_mount() == 0, "mount volume");
	check(exfat_ready() == 1, "mounted flag");
	check(exfat_info.cluster_count == 128, "cluster count");
	check(exfat_info.root_cluster == 2, "root cluster");
	check(exfat_free_clusters() == 125, "free clusters after mount");

	memset(&de, 0, sizeof(de));
	check(exfat_dir_lookup(2, 0, "hello.txt", &de) == 0,
	      "case-insensitive lookup");
	check(de.size == 12 && de.first_cluster == 4, "file metadata");
	check(exfat_read_chain(de.first_cluster, 1, 0, buf, 12) == 0,
	      "read original file");
	check(!memcmp(buf, "hello exfat\n", 12), "read content");

	check(exfat_dir_iterate(2, 0, list_cb, &la) == 0, "iterate root");
	check(la.count == 1 && strcmp(la.names, "HELLO.TXT") == 0,
	      "iterate name");

	check(exfat_dir_create(2, 0, "NEW.TXT", 0x20, &de) == 0,
	      "create file");
	check(de.first_cluster == 0 && de.size == 0, "new file empty");
	check(exfat_dir_lookup(2, 0, "NEW.TXT", &de) == 0,
	      "lookup new file");
	check(exfat_dir_create(2, 0, "NEW.TXT", 0x20, &de) == -EEXIST,
	      "duplicate rejected");
	c = exfat_alloc_cluster();
	check(c == 5, "alloc next free cluster");
	check(exfat_zero_cluster(c) == 0, "zero new cluster");
	check(exfat_fat_set(c, EXFAT_EOC) == 0, "terminate chain");
	check(exfat_write_chain(c, 0, expect, 16) == 0, "write data");
	check(exfat_update_entry(2, 0, de.entry_slot, c, 16, 1) == 0,
	      "update size");
	memset(&de, 0, sizeof(de));
	check(exfat_dir_lookup(2, 0, "NEW.TXT", &de) == 0,
	      "lookup after write");
	check(de.size == 16 && de.first_cluster == 5, "written metadata");
	memset(buf, 0, sizeof(buf));
	check(exfat_read_chain(de.first_cluster, 0, 0, buf, 16) == 0,
	      "read written data");
	check(!memcmp(buf, expect, 16), "written content");
	check(exfat_free_clusters() == 124, "free count after alloc");

	check(exfat_dir_rename(2, 0, "NEW.TXT", 2, 0, "MOVED.TXT") == 0,
	      "rename file");
	check(exfat_dir_lookup(2, 0, "NEW.TXT", &de) < 0, "old name gone");
	check(exfat_dir_lookup(2, 0, "MOVED.TXT", &de) == 0,
	      "new name present");
	check(strcmp(de.name, "MOVED.TXT") == 0, "renamed entry name");

	check(exfat_dir_create(2, 0, "DIR1", EXFAT_ATTR_DIR, &de) == 0,
	      "create directory");
	check(de.first_cluster != 0, "dir allocated cluster");
	check(exfat_dir_lookup(2, 0, "DIR1", &de) == 0, "lookup directory");
	check(exfat_dir_unlink(2, 0, "DIR1", 0) == -ENOTDIR ||
	      exfat_dir_unlink(2, 0, "DIR1", 0) == -EISDIR,
	      "file unlink rejects dir");
	check(exfat_dir_unlink(2, 0, "DIR1", 1) == 0, "remove directory");
	{
		int ur = exfat_dir_unlink(2, 0, "MOVED.TXT", 0);

		if (ur != 0)
			printf("unlink MOVED.TXT rc=%d\n", ur);
		check(ur == 0, "unlink file");
	}
	check(exfat_dir_lookup(2, 0, "MOVED.TXT", &de) < 0, "file removed");
	check(exfat_free_clusters() == 125, "clusters reclaimed");

	/* Persistence across remount: remove HELLO.TXT comes from disk image. */
	exfat_mounted = 0;
	check(exfat_mount() == 0, "remount volume");
	check(exfat_dir_lookup(2, 0, "NEW.TXT", &de) < 0,
	      "deleted and renamed entries stay gone");
	check(exfat_dir_lookup(2, 0, "MOVED.TXT", &de) < 0,
	      "renamed then deleted stays gone");

	printf("exfat_test: %s (%d checks, %d failures)\n",
	       fails ? "FAIL" : "PASS", checks, fails);
	free(disk);
	return fails ? 1 : 0;
}
