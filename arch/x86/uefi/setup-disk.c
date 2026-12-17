/* SPDX-License-Identifier: GPL-2.0 */
#include <kernel/string.h>

#include "setup.h"

#define CHUNK_BYTES 65536U

static u8 zero_chunk[CHUNK_BYTES] __attribute__((aligned(4096)));

static int valid_disk(EFI_BLOCK_IO_PROTOCOL *disk)
{
	return disk && disk->Media && disk->Media->BlockSize == SETUP_SECTOR_SIZE;
}

int setup_block_read(EFI_BLOCK_IO_PROTOCOL *disk, u64 lba, void *buf,
		     u64 bytes)
{
	u8 *out = buf;
	u64 offset = 0;

	if (!valid_disk(disk) || (bytes & (SETUP_SECTOR_SIZE - 1)))
		return -1;
	while (offset < bytes) {
		u64 chunk = bytes - offset;
		EFI_STATUS r;

		if (chunk > CHUNK_BYTES)
			chunk = CHUNK_BYTES;
		r = disk->ReadBlocks(disk, disk->Media->MediaId,
				     lba + offset / SETUP_SECTOR_SIZE, chunk,
				     out + offset);
		if (r != 0)
			return -1;
		offset += chunk;
	}
	return 0;
}

int setup_block_write(EFI_BLOCK_IO_PROTOCOL *disk, u64 lba, const void *buf,
		      u64 bytes)
{
	const u8 *in = buf;
	u64 offset = 0;

	if (!valid_disk(disk) || (bytes & (SETUP_SECTOR_SIZE - 1)))
		return -1;
	if (lba + bytes / SETUP_SECTOR_SIZE >

	    disk->Media->LastBlock + 1)
		return -1;
	while (offset < bytes) {
		u64 chunk = bytes - offset;
		EFI_STATUS r;

		if (chunk > CHUNK_BYTES)
			chunk = CHUNK_BYTES;
		r = disk->WriteBlocks(disk, disk->Media->MediaId,
				      lba + offset / SETUP_SECTOR_SIZE, chunk,
				      in + offset);
		if (r != 0)
			return -1;
		offset += chunk;
	}
	return 0;
}

int setup_write_zeros(EFI_BLOCK_IO_PROTOCOL *disk, u64 lba, u64 bytes)
{
	u64 offset = 0;

	while (offset < bytes) {
		u64 chunk = bytes - offset;

		if (chunk > CHUNK_BYTES)
			chunk = CHUNK_BYTES;
		if (setup_block_write(disk, lba + offset / SETUP_SECTOR_SIZE,
				      zero_chunk, chunk) < 0)
			return -1;
		offset += chunk;
	}
	return 0;
}

int setup_disk_flush(EFI_BLOCK_IO_PROTOCOL *disk)
{
	if (!valid_disk(disk))
		return -1;
	if (disk->FlushBlocks && disk->FlushBlocks(disk) != 0)
		return -1;
	return 0;
}

static void put32(u8 *p, u32 v)
{
	p[0] = (u8)v;
	p[1] = (u8)(v >> 8);
	p[2] = (u8)(v >> 16);
	p[3] = (u8)(v >> 24);
}

static void chs(u8 *out, u64 lba)
{
	u64 cyl = lba / (255ULL * 63ULL);

	if (cyl > 1023) {
		out[0] = 0xfe;
		out[1] = 0xff;
		out[2] = 0xff;
		return;
	}
	out[0] = (u8)((lba / 63) % 255);
	out[1] = (u8)((lba % 63) + 1 + ((cyl >> 2) & 0xc0));
	out[2] = (u8)cyl;
}

static void mbr_entry(u8 *e, u8 bootable, u8 type, u64 start, u64 sectors)
{
	u8 first[3];
	u8 last[3];

	memset(e, 0, 16);
	chs(first, start);
	chs(last, start + sectors - 1);
	e[0] = bootable;
	memcpy(e + 1, first, 3);
	e[4] = type;
	memcpy(e + 5, last, 3);
	put32(e + 8, (u32)start);
	put32(e + 12, (u32)sectors);
}

int setup_write_mbr(EFI_BLOCK_IO_PROTOCOL *disk, u64 esp_lba,
		    u64 esp_sectors, u64 ext2_lba, u64 ext2_sectors)
{
	u8 mbr[SETUP_SECTOR_SIZE];

	if (!valid_disk(disk) || !esp_sectors || !ext2_sectors ||
	    esp_lba < 1 || ext2_lba != esp_lba + esp_sectors ||
	    esp_lba > 0xffffffffULL || ext2_lba > 0xffffffffULL ||
	    esp_sectors > 0xffffffffULL || ext2_sectors > 0xffffffffULL ||
	    ext2_lba + ext2_sectors > disk->Media->LastBlock + 1)
		return -1;
	memset(mbr, 0, sizeof(mbr));
	memcpy(mbr + 440, "IROS", 4);
	mbr[446 + 0] = 0x80;
	mbr_entry(mbr + 446, 0x80, 0xef, esp_lba, esp_sectors);
	mbr_entry(mbr + 446 + 16, 0x00, 0x83, ext2_lba, ext2_sectors);
	mbr[510] = 0x55;
	mbr[511] = 0xaa;
	return setup_block_write(disk, 0, mbr, sizeof(mbr));
}