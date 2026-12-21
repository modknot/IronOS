/* SPDX-License-Identifier: GPL-2.0 */
/*
 * MBR, extended EBR chain or GPT. Records each partition's byte range and
 * probes sector zero so the mount code knows what to try.
 */

#include <kernel/block.h>
#include <kernel/partition.h>
#include <kernel/printk.h>
#include <kernel/string.h>
#include <kernel/types.h>

static struct partition_info parts[PART_MAX];
static int part_total;

static int read_sector(u64 lba, void *buf)
{
	return block_read(lba, 1, buf);
}

static int looks_like_fat32(const u8 *b)
{
	if (b[510] != 0x55 || b[511] != 0xaa)
		return 0;
	if (*(const u16 *)(b + 22) != 0)
		return 0;
	if (*(const u32 *)(b + 36) == 0 || b[13] == 0)
		return 0;
	if (*(const u32 *)(b + 44) < 2)
		return 0;
	return 1;
}

static int probe_fs(u64 start, u64 sectors)
{
	u8 vbr[512];
	u8 super[1024];

	if (!sectors || read_sector(start, vbr) < 0)
		return PART_FS_UNKNOWN;

	if (!memcmp(vbr + 3, "EXFAT   ", 8) &&
	    vbr[510] == 0x55 && vbr[511] == 0xaa)
		return PART_FS_EXFAT;
	if (!memcmp(vbr + 3, "NTFS    ", 8))
		return PART_FS_NTFS;
	if (looks_like_fat32(vbr))
		return PART_FS_FAT32;
	if (sectors > 3 && block_read(start + 2, 2, super) == 0 &&
	    *(const u16 *)(super + 56) == 0xef53)
		return PART_FS_EXT2;

	return PART_FS_UNKNOWN;
}

static void add_part(int scheme, int index, int bootable, u8 type,
		     u64 start, u64 sectors)
{
	struct partition_info *p;

	if (part_total >= PART_MAX || !sectors ||
	    start >= block_sectors() ||
	    sectors > block_sectors() - start)
		return;

	p = &parts[part_total++];
	memset(p, 0, sizeof(*p));
	p->used = 1;
	p->scheme = scheme;
	p->index = index;
	p->bootable = bootable;
	p->type = type;
	p->start_lba = start;
	p->sectors = sectors;
	p->fs = probe_fs(start, sectors);
}

static void scan_mbr(void)
{
	u8 mbr[512];
	int i;
	u64 ebr_base = 0;
	int ebr_index = 4;

	if (read_sector(0, mbr) < 0)
		return;

	for (i = 0; i < 4; i++) {
		u8 *e = mbr + 0x1be + i * 16;
		u32 start = *(const u32 *)(e + 8);
		u32 count = *(const u32 *)(e + 12);
		u8 type = e[4];

		if (!count)
			continue;

		add_part(1, i + 1, e[0] & 0x80, type, start, count);

		if (type == 0x05 || type == 0x0f || type == 0x85)
			ebr_base = start;
	}

	/* Walk the EBR chain for logical partitions. */
	while (ebr_base && ebr_index < PART_MAX) {
		u8 ebr[512];
		u8 *e;
		u32 rel;
		u32 count;
		u32 next;

		if (read_sector(ebr_base, ebr) < 0)
			break;

		e = ebr + 0x1be;
		rel = *(const u32 *)(e + 8);
		count = *(const u32 *)(e + 12);
		if (count)
			add_part(1, ebr_index, e[0] & 0x80, e[4],
				 ebr_base + rel, count);

		e = ebr + 0x1ce;
		next = *(const u32 *)(e + 8);
		if (!next)
			break;
		ebr_base += next;
		ebr_index++;
	}
}

static void scan_gpt(void)
{
	u8 hdr[512];
	u64 entries_lba;
	u32 entries_count;
	u32 entry_size;
	u32 i;

	if (read_sector(1, hdr) < 0)
		return;
	if (memcmp(hdr, "EFI PART", 8))
		return;

	entries_lba = *(const u64 *)(hdr + 0x48);
	entries_count = *(const u32 *)(hdr + 0x50);
	entry_size = *(const u32 *)(hdr + 0x54);
	if (!entries_lba || !entries_count || entry_size < 128 ||
	    entry_size > 512 || entries_count > 128)
		return;

	u8 sector[512];
	int sector_loaded = 0;

	for (i = 0; i < entries_count && part_total < PART_MAX; i++) {
		u64 lba = entries_lba + ((u64)i * entry_size) / 512;
		u32 offset = (i * entry_size) % 512;
		const u8 *entry;

		if (entry_size != 128 || offset + entry_size > 512)
			break;

		if (!sector_loaded || offset == 0) {
			if (read_sector(lba, sector) < 0)
				break;
			sector_loaded = 1;
		}
		entry = sector + offset;

		/* Type GUID all zero means the entry is unused. */
		{
			const u8 *g = entry;
			int zero = 1;
			int j;

			for (j = 0; j < 16; j++) {
				if (g[j]) {
					zero = 0;
					break;
				}
			}
			if (zero)
				continue;
		}

		{
			u64 first = *(const u64 *)(entry + 0x20);
			u64 last = *(const u64 *)(entry + 0x28);

			if (last < first)
				continue;
			add_part(2, i + 1, 0, 0, first, last - first + 1);
		}
	}
}

int part_scan(void)
{
	u8 mbr[512];

	part_total = 0;

	if (!block_ready() || read_sector(0, mbr) < 0)
		return -1;

	if (mbr[510] != 0x55 || mbr[511] != 0xaa) {
		int fs = probe_fs(0, block_sectors());

		if (fs != PART_FS_UNKNOWN)
			add_part(0, 1, 0, 0, 0, block_sectors());
		return part_total;
	}

	if (mbr[0x1be + 4] == 0xee)
		scan_gpt();
	else
		scan_mbr();

	return part_total;
}

int part_count(void)
{
	return part_total;
}

const struct partition_info *part_get(int index)
{
	if (index < 0 || index >= part_total)
		return NULL;
	return &parts[index];
}

const char *part_fs_name(int fs)
{
	switch (fs) {
	case PART_FS_FAT32:
		return "FAT32";
	case PART_FS_NTFS:
		return "NTFS";
	case PART_FS_EXT2:
		return "ext2";
	case PART_FS_EXFAT:
		return "exFAT";
	default:
		return "unknown";
	}
}

void part_print(void)
{
	int i;

	if (!part_total) {
		printk("part: no partition table (bare volume)\n");
		return;
	}

	for (i = 0; i < part_total; i++) {
		const struct partition_info *p = &parts[i];

		printk("part: %s p%d %s %llu..%llu (%llu MiB)%s\n",
		       p->scheme == 2 ? "GPT" :
		       p->scheme == 1 ? "MBR" : "RAW", p->index,
		       part_fs_name(p->fs),
		       (unsigned long long)p->start_lba,
		       (unsigned long long)(p->start_lba + p->sectors - 1),
		       (unsigned long long)(p->sectors >> 11),
		       p->bootable ? " boot" : "");
	}
}
