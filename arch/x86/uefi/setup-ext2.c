/* SPDX-License-Identifier: GPL-2.0 */
#include <kernel/crc32.h>
#include <kernel/string.h>
#include <kernel/wal.h>

#include "setup.h"

#define EXT2_BLOCK_SIZE		4096U
#define EXT2_BLOCKS_PER_GROUP	32768U
#define EXT2_INODES_PER_GROUP	512U
#define EXT2_INODE_SIZE		128U
#define EXT2_INODE_TABLE_BLOCKS	16U
#define EXT2_MAX_GROUPS		16384U
#define EXT2_SECTORS_PER_BLOCK	(EXT2_BLOCK_SIZE / SETUP_SECTOR_SIZE)
#define EXT2_RESERVED_INODES	11U

static u8 gdt_raw[EXT2_MAX_GROUPS * 32];
static u8 io_block[EXT2_BLOCK_SIZE];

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

int setup_format_ext2(EFI_BLOCK_IO_PROTOCOL *disk, u64 part_lba,
		      u64 part_sectors)
{
	u64 blocks64;
	u32 blocks_count;
	u32 group_count;
	u32 gdt_blocks;
	u32 bb0, ib0, it0, root_block, used0;
	u32 g;
	u64 free_blocks_total = 0;
	u64 free_inodes_total;
	u8 super[1024];

	if (part_sectors <= WAL_RESERVE_SECTORS +
			    (u64)64 * EXT2_SECTORS_PER_BLOCK)
		return -1;
	blocks64 = (part_sectors - WAL_RESERVE_SECTORS) /
		   EXT2_SECTORS_PER_BLOCK;

	if (blocks64 < 64)
		return -1;
	if (blocks64 > (u64)EXT2_MAX_GROUPS * EXT2_BLOCKS_PER_GROUP)
		blocks64 = (u64)EXT2_MAX_GROUPS * EXT2_BLOCKS_PER_GROUP;
	blocks_count = (u32)blocks64;
	group_count = (blocks_count + EXT2_BLOCKS_PER_GROUP - 1) /
		      EXT2_BLOCKS_PER_GROUP;

	for (;;) {
		u32 last_blocks;
		u32 min_last;

		gdt_blocks = (u32)(((u64)group_count * 32 + EXT2_BLOCK_SIZE - 1) /
				   EXT2_BLOCK_SIZE);
		bb0 = 1 + gdt_blocks;
		ib0 = bb0 + 1;
		it0 = ib0 + 1;
		root_block = it0 + EXT2_INODE_TABLE_BLOCKS;
		used0 = root_block + 1;
		last_blocks = blocks_count -
			      (group_count - 1) * EXT2_BLOCKS_PER_GROUP;
		min_last = group_count == 1 ? used0 :
			   2 + EXT2_INODE_TABLE_BLOCKS;
		if (last_blocks >= min_last)
			break;
		if (group_count == 1)
			return -1;
		group_count--;
		blocks_count = group_count * EXT2_BLOCKS_PER_GROUP;
	}
	if (blocks64 > (u64)EXT2_MAX_GROUPS * EXT2_BLOCKS_PER_GROUP)
		blocks_count = (u32)((u64)EXT2_MAX_GROUPS *
				     EXT2_BLOCKS_PER_GROUP);

	memset(gdt_raw, 0, (u64)gdt_blocks * EXT2_BLOCK_SIZE);
	for (g = 0; g < group_count; g++) {
		u8 *d = gdt_raw + (u64)g * 32;
		u32 start = g * EXT2_BLOCKS_PER_GROUP;
		u32 group_blocks = blocks_count - start;
		u32 bb, ib, it, used, free_blocks;
		u16 free_inodes, used_dirs;

		if (group_blocks > EXT2_BLOCKS_PER_GROUP)
			group_blocks = EXT2_BLOCKS_PER_GROUP;
		if (g == 0) {
			bb = bb0;
			ib = ib0;
			it = it0;
			used = used0;
			free_inodes = EXT2_INODES_PER_GROUP -
				      EXT2_RESERVED_INODES;
			used_dirs = 1;
		} else {
			bb = start;
			ib = start + 1;
			it = start + 2;
			used = 2 + EXT2_INODE_TABLE_BLOCKS;
			free_inodes = EXT2_INODES_PER_GROUP;
			used_dirs = 0;
		}
		if (group_blocks <= used)
			return -1;
		free_blocks = group_blocks - used;
		put32(d + 0, bb);
		put32(d + 4, ib);
		put32(d + 8, it);
		put16(d + 12, (u16)free_blocks);
		put16(d + 14, free_inodes);
		put16(d + 16, used_dirs);
		free_blocks_total += free_blocks;
	}
	free_inodes_total = (u64)group_count * EXT2_INODES_PER_GROUP -
			    EXT2_RESERVED_INODES;

	memset(super, 0, sizeof(super));
	put32(super + 0, group_count * EXT2_INODES_PER_GROUP);
	put32(super + 4, blocks_count);
	put32(super + 8, 0);
	put32(super + 12, (u32)free_blocks_total);
	put32(super + 16, (u32)free_inodes_total);
	put32(super + 20, 0);
	put32(super + 24, 2);
	put32(super + 28, 2);
	put32(super + 32, EXT2_BLOCKS_PER_GROUP);
	put32(super + 36, EXT2_BLOCKS_PER_GROUP);
	put32(super + 40, EXT2_INODES_PER_GROUP);
	put32(super + 44, 0);
	put32(super + 48, 0);
	put16(super + 52, 0);
	put16(super + 54, 0xffff);
	put16(super + 56, 0xef53);
	put16(super + 58, 1);
	put16(super + 60, 1);
	put16(super + 62, 0);
	put32(super + 64, 0);
	put32(super + 68, 0);
	put32(super + 72, 0);
	put32(super + 76, 1);
	put16(super + 80, 0);
	put16(super + 82, 0);
	put32(super + 84, EXT2_RESERVED_INODES);
	put16(super + 88, EXT2_INODE_SIZE);
	put16(super + 90, 0);
	put32(super + 92, 0x0008);
	put32(super + 96, 0x0002);
	put32(super + 100, 0x0003);
	memcpy(super + 104, "IronOS-000000001", 16);
	memcpy(super + 120, "IronOS", 6);

	memset(io_block, 0, sizeof(io_block));
	memcpy(io_block + 1024, super, sizeof(super));
	if (setup_block_write(disk, part_lba, io_block,
			      EXT2_BLOCK_SIZE) < 0)
		return -1;

	if (setup_block_write(disk,
			      part_lba + (u64)EXT2_SECTORS_PER_BLOCK,
			      gdt_raw,
			      (u64)gdt_blocks * EXT2_BLOCK_SIZE) < 0)
		return -1;

	memset(io_block, 0, sizeof(io_block));
	for (g = 0; g < used0; g++)
		io_block[g >> 3] |= (u8)(1U << (g & 7));
	if (setup_block_write(disk,
			      part_lba + (u64)bb0 * EXT2_SECTORS_PER_BLOCK,
			      io_block, EXT2_BLOCK_SIZE) < 0)
		return -1;

	memset(io_block, 0, sizeof(io_block));
	for (g = 0; g < EXT2_RESERVED_INODES; g++)
		io_block[g >> 3] |= (u8)(1U << (g & 7));
	if (setup_block_write(disk,
			      part_lba + (u64)ib0 * EXT2_SECTORS_PER_BLOCK,
			      io_block, EXT2_BLOCK_SIZE) < 0)
		return -1;

	memset(io_block, 0, sizeof(io_block));
	{
		u8 *ino = io_block + EXT2_INODE_SIZE;

		put16(ino + 0, 0x41ed);
		put16(ino + 2, 0);
		put32(ino + 4, EXT2_BLOCK_SIZE);
		put32(ino + 8, 0);
		put32(ino + 12, 0);
		put32(ino + 16, 0);
		put32(ino + 20, 0);
		put16(ino + 24, 0);
		put16(ino + 26, 2);
		put32(ino + 28, EXT2_BLOCK_SIZE / SETUP_SECTOR_SIZE);
		put32(ino + 32, 0);
		put32(ino + 40, root_block);
	}
	if (setup_block_write(disk,
			      part_lba + (u64)it0 * EXT2_SECTORS_PER_BLOCK,
			      io_block, EXT2_BLOCK_SIZE) < 0)
		return -1;
	if (EXT2_INODE_TABLE_BLOCKS > 1 &&
	    setup_write_zeros(disk,
			      part_lba + (u64)(it0 + 1) * EXT2_SECTORS_PER_BLOCK,
			      (u64)(EXT2_INODE_TABLE_BLOCKS - 1) *
			      EXT2_BLOCK_SIZE) < 0)
		return -1;

	memset(io_block, 0, sizeof(io_block));
	put32(io_block + 0, 2);
	put16(io_block + 4, 12);
	io_block[6] = 1;
	io_block[7] = 2;
	io_block[8] = '.';
	put32(io_block + 12, 2);
	put16(io_block + 16, EXT2_BLOCK_SIZE - 12);
	io_block[18] = 2;
	io_block[19] = 2;
	io_block[20] = '.';
	io_block[21] = '.';
	if (setup_block_write(disk,
			      part_lba + (u64)root_block * EXT2_SECTORS_PER_BLOCK,
			      io_block, EXT2_BLOCK_SIZE) < 0)
		return -1;

	for (g = 1; g < group_count; g++) {
		u64 lba = part_lba +
			  (u64)g * EXT2_BLOCKS_PER_GROUP *
			  EXT2_SECTORS_PER_BLOCK;

		if (setup_write_zeros(disk, lba,
				      (u64)(2 + EXT2_INODE_TABLE_BLOCKS) *
				      EXT2_BLOCK_SIZE) < 0)
			return -1;
	}
	{
		u64 journal_lba = part_lba + part_sectors -
				  WAL_RESERVE_SECTORS;
		struct wal_disk_header header;
		u8 wal_headers[WAL_HEADER_SIZE * 2];

		memset(&header, 0, sizeof(header));
		memcpy(header.magic, WAL_MAGIC, 8);
		header.version = WAL_VERSION;
		header.header_size = WAL_HEADER_SIZE;
		header.journal_lba = journal_lba;
		header.journal_sectors = WAL_MAX_RECORDS * WAL_REC_SECTORS;
		header.active = 0;
		header.seq = 1;
		header.count = 0;
		header.record_sectors = WAL_REC_SECTORS;
		header.data_start = part_lba;
		header.data_end = journal_lba;
		header.stamp = 1;
		header.crc = crc32_buf(&header, WAL_HEADER_CRC_LEN);
		memcpy(wal_headers, &header, WAL_HEADER_SIZE);
		memcpy(wal_headers + WAL_HEADER_SIZE, &header, WAL_HEADER_SIZE);
		if (setup_block_write(disk, journal_lba, wal_headers,
				      sizeof(wal_headers)) < 0)
			return -1;
	}
	return 0;
}