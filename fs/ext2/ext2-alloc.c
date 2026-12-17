/* SPDX-License-Identifier: GPL-2.0 */
#include "ext2-internal.h"

int ext2_alloc_block(struct ext2_volume *vol, u32 *block_out)
{
	u8 *bitmap;
	u8 desc[32];
	u8 super[1024];
	u32 group;

	bitmap = kmalloc(vol->block_size);
	if (!bitmap)
		return -ENOMEM;
	for (group = 0; group < vol->group_count; group++) {
		u64 desc_offset = (u64)(vol->first_data_block + 1) *
				  vol->block_size + (u64)group * sizeof(desc);
		u32 bitmap_block;
		u32 group_start;
		u32 free_count;
		u32 bit;

		if (ext2_read_bytes(vol, desc_offset, desc, sizeof(desc)) < 0)
			break;
		free_count = ext2_get16(desc + 12);
		if (!free_count)
			continue;
		bitmap_block = ext2_get32(desc);
		if (!bitmap_block || bitmap_block >= vol->blocks_count ||
		    ext2_read_bytes(vol,
				    (u64)bitmap_block * vol->block_size,
				    bitmap, vol->block_size) < 0)
			break;
		group_start = vol->first_data_block +
			      group * vol->blocks_per_group;
		for (bit = 0; bit < vol->blocks_per_group; bit++) {
			u32 candidate = group_start + bit;
			u64 super_free;

			if (candidate >= vol->blocks_count)
				break;
			if (bitmap[bit >> 3] & (1U << (bit & 7)))
				continue;
			bitmap[bit >> 3] |= (u8)(1U << (bit & 7));
			if (ext2_write_bytes(vol,
					     (u64)bitmap_block * vol->block_size,
					     bitmap, vol->block_size) < 0)
				goto io_error;
			ext2_put16(desc + 12, (u16)(free_count - 1));
			if (ext2_write_bytes(vol, desc_offset, desc,
					     sizeof(desc)) < 0)
				goto io_error;
			if (ext2_read_bytes(vol, 1024, super, sizeof(super)) < 0)
				goto io_error;
			super_free = ext2_get32(super + 12);
			if (!super_free)
				goto io_error;
			ext2_put32(super + 12, (u32)(super_free - 1));
			if (ext2_write_bytes(vol, 1024, super, sizeof(super)) < 0)
				goto io_error;
			*block_out = candidate;
			kfree(bitmap);
			return 0;
		}
	}
	kfree(bitmap);
	return -ENOSPC;

io_error:
	kfree(bitmap);
	return -EIO;
}

int ext2_set_label(struct inode *inode, const char *label);

int ext2_alloc_inode(struct ext2_volume *vol, int directory, u32 *ino_out)
{
	u8 *bitmap;
	u8 desc[32];
	u8 super[1024];
	u32 first_ino;
	u32 group;

	if (ext2_read_bytes(vol, 1024, super, sizeof(super)) < 0)
		return -EIO;
	first_ino = ext2_get32(super + 84);
	if (!first_ino)
		first_ino = 11;
	bitmap = kmalloc(vol->block_size);
	if (!bitmap)
		return -ENOMEM;

	for (group = 0; group < vol->group_count; group++) {
		u64 desc_offset = (u64)(vol->first_data_block + 1) *
				  vol->block_size + (u64)group * sizeof(desc);
		u32 bitmap_block;
		u32 free_count;
		u32 bit;

		if (ext2_read_bytes(vol, desc_offset, desc, sizeof(desc)) < 0) {
			break;
		}
		free_count = ext2_get16(desc + 14);
		if (!free_count) {
			continue;
		}
		bitmap_block = ext2_get32(desc + 4);
		if (!bitmap_block || bitmap_block >= vol->blocks_count ||
		    ext2_read_bytes(vol,
				    (u64)bitmap_block * vol->block_size,
				    bitmap, vol->block_size) < 0) {
			break;
		}
		for (bit = 0; bit < vol->inodes_per_group; bit++) {
			u32 candidate = group * vol->inodes_per_group + bit + 1;

			if (candidate > vol->inodes_count)
				break;
			if (candidate < first_ino ||
			    (bitmap[bit >> 3] & (1U << (bit & 7))))
				continue;
			bitmap[bit >> 3] |= (u8)(1U << (bit & 7));
			if (ext2_write_bytes(vol,
					     (u64)bitmap_block * vol->block_size,
					     bitmap, vol->block_size) < 0)
				goto io_error;
			ext2_put16(desc + 14, (u16)(free_count - 1));
			if (directory)
				ext2_put16(desc + 16,
				      (u16)(ext2_get16(desc + 16) + 1));
			if (ext2_write_bytes(vol, desc_offset, desc,
					     sizeof(desc)) < 0)
				goto io_error;
			if (ext2_read_bytes(vol, 1024, super, sizeof(super)) < 0)
				goto io_error;
			ext2_put32(super + 16, ext2_get32(super + 16) - 1);
			if (ext2_write_bytes(vol, 1024, super,
					     sizeof(super)) < 0)
				goto io_error;
			*ino_out = candidate;
			kfree(bitmap);
			return 0;
		}
	}
	kfree(bitmap);
	return -ENOSPC;

io_error:
	kfree(bitmap);
	return -EIO;
}

int ext2_free_block(struct ext2_volume *vol, u32 block)
{
	u8 *bitmap;
	u8 desc[32];
	u8 super[1024];
	u32 group;
	u32 bit;
	u32 bitmap_block;
	u64 desc_offset;
	int ret = -EIO;

	if (block <= vol->first_data_block || block >= vol->blocks_count)
		return -EINVAL;
	group = (block - vol->first_data_block) / vol->blocks_per_group;
	bit = (block - vol->first_data_block) % vol->blocks_per_group;
	if (group >= vol->group_count)
		return -EINVAL;
	desc_offset = (u64)(vol->first_data_block + 1) * vol->block_size +
		      (u64)group * sizeof(desc);
	bitmap = kmalloc(vol->block_size);
	if (!bitmap)
		return -ENOMEM;
	if (ext2_read_bytes(vol, desc_offset, desc, sizeof(desc)) < 0)
		goto out;
	bitmap_block = ext2_get32(desc);
	if (!bitmap_block || bitmap_block >= vol->blocks_count ||
	    ext2_read_bytes(vol, (u64)bitmap_block * vol->block_size,
			    bitmap, vol->block_size) < 0)
		goto out;
	if (!(bitmap[bit >> 3] & (1U << (bit & 7))))
		goto out;
	bitmap[bit >> 3] &= (u8)~(1U << (bit & 7));
	if (ext2_write_bytes(vol, (u64)bitmap_block * vol->block_size,
			     bitmap, vol->block_size) < 0)
		goto out;
	ext2_put16(desc + 12, (u16)(ext2_get16(desc + 12) + 1));
	if (ext2_write_bytes(vol, desc_offset, desc, sizeof(desc)) < 0 ||
	    ext2_read_bytes(vol, 1024, super, sizeof(super)) < 0)
		goto out;
	ext2_put32(super + 12, ext2_get32(super + 12) + 1);
	ret = ext2_write_bytes(vol, 1024, super, sizeof(super));
out:
	kfree(bitmap);
	return ret;
}

int ext2_free_inode(struct ext2_volume *vol, u32 ino, int directory)
{
	u8 *bitmap;
	u8 desc[32];
	u8 super[1024];
	u32 group;
	u32 bit;
	u32 bitmap_block;
	u64 desc_offset;
	int ret = -EIO;

	if (!ino || ino > vol->inodes_count)
		return -EINVAL;
	group = (ino - 1) / vol->inodes_per_group;
	bit = (ino - 1) % vol->inodes_per_group;
	if (group >= vol->group_count)
		return -EINVAL;
	desc_offset = (u64)(vol->first_data_block + 1) * vol->block_size +
		      (u64)group * sizeof(desc);
	bitmap = kmalloc(vol->block_size);
	if (!bitmap)
		return -ENOMEM;
	if (ext2_read_bytes(vol, desc_offset, desc, sizeof(desc)) < 0)
		goto out;
	bitmap_block = ext2_get32(desc + 4);
	if (!bitmap_block || bitmap_block >= vol->blocks_count ||
	    ext2_read_bytes(vol, (u64)bitmap_block * vol->block_size,
			    bitmap, vol->block_size) < 0)
		goto out;
	if (!(bitmap[bit >> 3] & (1U << (bit & 7))))
		goto out;
	bitmap[bit >> 3] &= (u8)~(1U << (bit & 7));
	if (ext2_write_bytes(vol, (u64)bitmap_block * vol->block_size,
			     bitmap, vol->block_size) < 0)
		goto out;
	ext2_put16(desc + 14, (u16)(ext2_get16(desc + 14) + 1));
	if (directory && ext2_get16(desc + 16))
		ext2_put16(desc + 16, (u16)(ext2_get16(desc + 16) - 1));
	if (ext2_write_bytes(vol, desc_offset, desc, sizeof(desc)) < 0 ||
	    ext2_read_bytes(vol, 1024, super, sizeof(super)) < 0)
		goto out;
	ext2_put32(super + 16, ext2_get32(super + 16) + 1);
	ret = ext2_write_bytes(vol, 1024, super, sizeof(super));
out:
	kfree(bitmap);
	return ret;
}

