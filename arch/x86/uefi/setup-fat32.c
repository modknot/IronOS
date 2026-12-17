/* SPDX-License-Identifier: GPL-2.0 */
#include <kernel/string.h>

#include "setup.h"

#define FAT32_RESERVED		32U
#define FAT32_NUM_FATS		2U
#define FAT32_SECTORS_PER_CLUSTER 1U
#define FAT32_FAT_BYTES		(1024U * SETUP_SECTOR_SIZE)
#define FAT32_EOC		0x0fffffffU
#define FAT32_DOS_DATE		0x5c21U

static u8 fat_image[FAT32_FAT_BYTES] __attribute__((aligned(4096)));
static u8 sector_buf[SETUP_SECTOR_SIZE] __attribute__((aligned(512)));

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

static void fat_name(u8 *out, const char *base, const char *ext)
{
	u32 i;

	for (i = 0; i < 11; i++)
		out[i] = ' ';
	for (i = 0; base[i] && i < 8; i++)
		out[i] = (u8)base[i];
	for (i = 0; ext[i] && i < 3; i++)
		out[8 + i] = (u8)ext[i];
}

static void fat_dir(u8 *slot, const char *base, const char *ext, u8 attr,
		    u32 cluster, u32 size)
{
	memset(slot, 0, 32);
	fat_name(slot, base, ext);
	slot[11] = attr;
	put16(slot + 14, 0);
	put16(slot + 16, FAT32_DOS_DATE);
	put16(slot + 18, FAT32_DOS_DATE);
	put16(slot + 20, (u16)(cluster >> 16));
	put16(slot + 22, 0);
	put16(slot + 24, FAT32_DOS_DATE);
	put16(slot + 26, (u16)cluster);
	put32(slot + 28, size);
}

static void fat_chain(u32 start, u32 count)
{
	u32 i;

	for (i = 0; i < count; i++)
		put32(fat_image + (start + i) * 4,
		      i + 1 == count ? FAT32_EOC : start + i + 1);
}

static int fat_write_cluster(EFI_BLOCK_IO_PROTOCOL *disk, u64 lba,
			     const u8 *data)
{
	return setup_block_write(disk, lba, data, SETUP_SECTOR_SIZE);
}

static int fat_write_payload(EFI_BLOCK_IO_PROTOCOL *disk, u64 lba,
			     const u8 *data, u64 size)
{
	u64 done = 0;

	while (size - done >= SETUP_SECTOR_SIZE) {
		u64 chunk = (size - done) & ~(u64)(SETUP_SECTOR_SIZE - 1);

		if (chunk > 65536)
			chunk = 65536;
		if (setup_block_write(disk, lba, data + done, chunk) < 0)
			return -1;
		done += chunk;
		lba += chunk / SETUP_SECTOR_SIZE;
	}
	if (done < size) {
		memset(sector_buf, 0, sizeof(sector_buf));
		memcpy(sector_buf, data + done, (u32)(size - done));
		if (setup_block_write(disk, lba, sector_buf,
				      SETUP_SECTOR_SIZE) < 0)
			return -1;
	}
	return 0;
}

int setup_format_fat32(EFI_BLOCK_IO_PROTOCOL *disk, u64 esp_lba,
		       u64 esp_sectors, const u8 *bootmgr, u64 bootmgr_size,
		       const u8 *kernel, u64 kernel_size)
{
	u64 reserved = FAT32_RESERVED;
	u64 fat_sectors = 1;
	u64 fs_sectors = esp_sectors - 2;
	u64 data_start;
	u64 clusters;
	u32 next = 2;
	u32 root_cluster, efi_cluster, boot_cluster, ironos_cluster;
	u32 a_cluster, b_cluster;
	u32 bootmgr_clusters, kernel_clusters;
	u32 bootmgr_start, ka_start, kb_start;
	u64 dir_lba;
	u8 *boot;

	if (esp_sectors < 70000 || esp_sectors > 0xffffffffULL ||
	    !bootmgr || !bootmgr_size || !kernel || !kernel_size)
		return -1;
	for (;;) {
		u64 needed;

		if (reserved + FAT32_NUM_FATS * fat_sectors >= fs_sectors)
			return -1;
		clusters = (fs_sectors - reserved -
			    FAT32_NUM_FATS * fat_sectors) /
			   FAT32_SECTORS_PER_CLUSTER;
		needed = (clusters + 2 + 127) / 128;
		if (needed <= fat_sectors)
			break;
		fat_sectors = needed;
		if (fat_sectors * SETUP_SECTOR_SIZE > FAT32_FAT_BYTES)
			return -1;
	}
	if (clusters < 65525 || clusters >= 0x0ffffff5ULL)
		return -1;
	data_start = reserved + FAT32_NUM_FATS * fat_sectors;

	bootmgr_clusters = (u32)((bootmgr_size + SETUP_SECTOR_SIZE - 1) /
				 SETUP_SECTOR_SIZE);
	kernel_clusters = (u32)((kernel_size + SETUP_SECTOR_SIZE - 1) /
				SETUP_SECTOR_SIZE);
	if (!bootmgr_clusters || !kernel_clusters)
		return -1;

	root_cluster = next++;
	efi_cluster = next++;
	boot_cluster = next++;
	ironos_cluster = next++;
	a_cluster = next++;
	b_cluster = next++;
	bootmgr_start = next;
	next += bootmgr_clusters;
	ka_start = next;
	next += kernel_clusters;
	kb_start = next;
	next += kernel_clusters;
	if ((u64)next - 2 > clusters)
		return -1;

	memset(fat_image, 0, FAT32_FAT_BYTES);
	put32(fat_image + 0, 0x0ffffff8U);
	put32(fat_image + 4, FAT32_EOC);
	fat_chain(root_cluster, 1);
	fat_chain(efi_cluster, 1);
	fat_chain(boot_cluster, 1);
	fat_chain(ironos_cluster, 1);
	fat_chain(a_cluster, 1);
	fat_chain(b_cluster, 1);
	fat_chain(bootmgr_start, bootmgr_clusters);
	fat_chain(ka_start, kernel_clusters);
	fat_chain(kb_start, kernel_clusters);

	if (setup_write_zeros(disk, esp_lba, reserved * SETUP_SECTOR_SIZE) < 0)
		return -1;
	dir_lba = esp_lba + data_start + (root_cluster - 2);
	memset(sector_buf, 0, sizeof(sector_buf));
	fat_dir(sector_buf + 0, "EFI", "", 0x10, efi_cluster, 0);
	if (fat_write_cluster(disk, dir_lba, sector_buf) < 0)
		return -1;

	dir_lba = esp_lba + data_start + (efi_cluster - 2);
	memset(sector_buf, 0, sizeof(sector_buf));
	fat_dir(sector_buf + 0, "BOOT", "", 0x10, boot_cluster, 0);
	fat_dir(sector_buf + 32, "IRONOS", "", 0x10, ironos_cluster, 0);
	if (fat_write_cluster(disk, dir_lba, sector_buf) < 0)
		return -1;

	dir_lba = esp_lba + data_start + (boot_cluster - 2);
	memset(sector_buf, 0, sizeof(sector_buf));
	fat_dir(sector_buf + 0, "BOOTX64", "EFI", 0x20, bootmgr_start,
		(u32)bootmgr_size);
	if (fat_write_cluster(disk, dir_lba, sector_buf) < 0)
		return -1;

	dir_lba = esp_lba + data_start + (ironos_cluster - 2);
	memset(sector_buf, 0, sizeof(sector_buf));
	fat_dir(sector_buf + 0, "A", "", 0x10, a_cluster, 0);
	fat_dir(sector_buf + 32, "B", "", 0x10, b_cluster, 0);
	if (fat_write_cluster(disk, dir_lba, sector_buf) < 0)
		return -1;

	dir_lba = esp_lba + data_start + (a_cluster - 2);
	memset(sector_buf, 0, sizeof(sector_buf));
	fat_dir(sector_buf + 0, "BOOTX64", "EFI", 0x20, ka_start,
		(u32)kernel_size);
	if (fat_write_cluster(disk, dir_lba, sector_buf) < 0)
		return -1;

	dir_lba = esp_lba + data_start + (b_cluster - 2);
	memset(sector_buf, 0, sizeof(sector_buf));
	fat_dir(sector_buf + 0, "BOOTX64", "EFI", 0x20, kb_start,
		(u32)kernel_size);
	if (fat_write_cluster(disk, dir_lba, sector_buf) < 0)
		return -1;

	if (fat_write_payload(disk,
			      esp_lba + data_start + (bootmgr_start - 2),
			      bootmgr, bootmgr_size) < 0 ||
	    fat_write_payload(disk,
			      esp_lba + data_start + (ka_start - 2),
			      kernel, kernel_size) < 0 ||
	    fat_write_payload(disk,
			      esp_lba + data_start + (kb_start - 2),
			      kernel, kernel_size) < 0)
		return -1;

	if (setup_block_write(disk, esp_lba + reserved, fat_image,
			      fat_sectors * SETUP_SECTOR_SIZE) < 0 ||
	    setup_block_write(disk,
			      esp_lba + reserved + fat_sectors,
			      fat_image, fat_sectors * SETUP_SECTOR_SIZE) < 0)
		return -1;

	memset(sector_buf, 0, sizeof(sector_buf));
	sector_buf[0] = 0xeb;
	sector_buf[1] = 0x58;
	sector_buf[2] = 0x90;
	memcpy(sector_buf + 3, "IRONOS  ", 8);
	put16(sector_buf + 11, SETUP_SECTOR_SIZE);
	sector_buf[13] = FAT32_SECTORS_PER_CLUSTER;
	put16(sector_buf + 14, FAT32_RESERVED);
	sector_buf[16] = FAT32_NUM_FATS;
	put16(sector_buf + 17, 0);
	put16(sector_buf + 19, 0);
	sector_buf[21] = 0xf8;
	put16(sector_buf + 22, 0);
	put16(sector_buf + 24, 63);
	put16(sector_buf + 26, 255);
	put32(sector_buf + 28, (u32)esp_lba);
	put32(sector_buf + 32, (u32)fs_sectors);
	put32(sector_buf + 36, (u32)fat_sectors);
	put16(sector_buf + 40, 0);
	put16(sector_buf + 42, 0);
	put32(sector_buf + 44, 2);
	put16(sector_buf + 48, 1);
	put16(sector_buf + 50, 6);
	sector_buf[64] = 0x80;
	sector_buf[65] = 0;
	sector_buf[66] = 0x29;
	put32(sector_buf + 67, 0x49524f53U);
	memcpy(sector_buf + 71, "IRONOS_ESP ", 11);
	memcpy(sector_buf + 82, "FAT32   ", 8);
	sector_buf[510] = 0x55;
	sector_buf[511] = 0xaa;
	if (setup_block_write(disk, esp_lba, sector_buf, sizeof(sector_buf)) < 0 ||
	    setup_block_write(disk, esp_lba + 6, sector_buf,
			      sizeof(sector_buf)) < 0)
		return -1;

	boot = sector_buf;
	memset(boot, 0, sizeof(sector_buf));
	put32(boot + 0, 0x41615252U);
	put32(boot + 484, 0x61417272U);
	put32(boot + 488, (u32)(clusters - (next - 2)));
	put32(boot + 492, next);
	put32(boot + 508, 0xaa550000U);
	if (setup_block_write(disk, esp_lba + 1, boot, sizeof(sector_buf)) < 0 ||
	    setup_block_write(disk, esp_lba + 7, boot,
			      sizeof(sector_buf)) < 0)
		return -1;
	return 0;
}