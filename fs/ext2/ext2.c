/* SPDX-License-Identifier: GPL-2.0 */
#include "ext2-internal.h"

struct ext2_volume volumes[PART_MAX];
u32 volume_count;

int ext2_tx_begin(struct ext2_volume *vol)
{
	int ret;

	if (!wal_ready(&vol->wal))
		return 0;
	ret = wal_begin(&vol->wal);
	return ret < 0 ? -EIO : ret;
}

int ext2_tx_end(struct ext2_volume *vol, int transaction, int status)
{
	if (transaction == 1) {
		if (status < 0) {
			(void)wal_abort(&vol->wal);
			return status;
		}
		return wal_commit(&vol->wal) < 0 ? -EIO : status;
	}
	if (status < 0)
		return status;
	return block_flush() < 0 ? -EIO : status;
}

u16 ext2_get16(const u8 *p)
{
	return (u16)p[0] | ((u16)p[1] << 8);
}

u32 ext2_get32(const u8 *p)
{
	return (u32)p[0] | ((u32)p[1] << 8) |
	       ((u32)p[2] << 16) | ((u32)p[3] << 24);
}

void ext2_put16(u8 *p, u16 value)
{
	p[0] = (u8)value;
	p[1] = (u8)(value >> 8);
}

void ext2_put32(u8 *p, u32 value)
{
	p[0] = (u8)value;
	p[1] = (u8)(value >> 8);
	p[2] = (u8)(value >> 16);
	p[3] = (u8)(value >> 24);
}

int ext2_read_bytes(struct ext2_volume *vol, u64 offset,
			   void *buffer, size_t length)
{
	u8 sector[BLOCK_SECTOR_SIZE];
	u8 *out = buffer;
	u64 volume_bytes = vol->sectors * BLOCK_SECTOR_SIZE;

	if (offset > volume_bytes || length > volume_bytes - offset)
		return -EIO;
	while (length) {
		u64 lba = vol->start_lba + offset / BLOCK_SECTOR_SIZE;
		u32 in_sector = (u32)(offset % BLOCK_SECTOR_SIZE);
		size_t chunk = BLOCK_SECTOR_SIZE - in_sector;

		if (chunk > length)
			chunk = length;
		if (wal_ready(&vol->wal)) {
			if (wal_read_sector(&vol->wal, lba, sector) < 0)
				return -EIO;
		} else if (block_read(lba, 1, sector) < 0) {
			return -EIO;
		}
		memcpy(out, sector + in_sector, chunk);
		out += chunk;
		offset += chunk;
		length -= chunk;
	}
	return 0;
}

int ext2_write_bytes(struct ext2_volume *vol, u64 offset,
			    const void *buffer, size_t length)
{
	u8 sector[BLOCK_SECTOR_SIZE];
	const u8 *in = buffer;
	u64 volume_bytes = vol->sectors * BLOCK_SECTOR_SIZE;

	if (offset > volume_bytes || length > volume_bytes - offset)
		return -EIO;
	while (length) {
		u64 lba = vol->start_lba + offset / BLOCK_SECTOR_SIZE;
		u32 in_sector = (u32)(offset % BLOCK_SECTOR_SIZE);
		size_t chunk = BLOCK_SECTOR_SIZE - in_sector;

		if (chunk > length)
			chunk = length;
		if (wal_ready(&vol->wal)) {
			if (wal_read_sector(&vol->wal, lba, sector) < 0)
				return -EIO;
		} else if (block_read(lba, 1, sector) < 0) {
			return -EIO;
		}
		memcpy(sector + in_sector, in, chunk);
		if ((wal_ready(&vol->wal) ?
		     wal_write_sector(&vol->wal, lba, sector) :
		     block_write(lba, 1, sector)) < 0)
			return -EIO;
		in += chunk;
		offset += chunk;
		length -= chunk;
	}
	return 0;
}

int ext2_read_inode(struct ext2_volume *vol, u32 ino, u8 *raw)
{
	u8 group_desc[32];
	u32 group;
	u32 index;
	u32 table_block;
	u64 desc_offset;
	u64 inode_offset;

	if (!ino || ino > vol->inodes_count)
		return -ENOENT;
	group = (ino - 1) / vol->inodes_per_group;
	index = (ino - 1) % vol->inodes_per_group;
	if (group >= vol->group_count)
		return -EIO;

	desc_offset = (u64)(vol->first_data_block + 1) * vol->block_size +
		      (u64)group * sizeof(group_desc);
	if (ext2_read_bytes(vol, desc_offset, group_desc, sizeof(group_desc)) < 0)
		return -EIO;
	table_block = ext2_get32(group_desc + 8);
	if (!table_block || table_block >= vol->blocks_count)
		return -EIO;

	inode_offset = (u64)table_block * vol->block_size +
		       (u64)index * vol->inode_size;
	return ext2_read_bytes(vol, inode_offset, raw, vol->inode_size);
}

int ext2_write_inode(struct ext2_volume *vol, u32 ino, const u8 *raw)
{
	u8 group_desc[32];
	u32 group;
	u32 index;
	u32 table_block;
	u64 desc_offset;
	u64 inode_offset;

	if (!ino || ino > vol->inodes_count)
		return -ENOENT;
	group = (ino - 1) / vol->inodes_per_group;
	index = (ino - 1) % vol->inodes_per_group;
	if (group >= vol->group_count)
		return -EIO;

	desc_offset = (u64)(vol->first_data_block + 1) * vol->block_size +
		      (u64)group * sizeof(group_desc);
	if (ext2_read_bytes(vol, desc_offset, group_desc, sizeof(group_desc)) < 0)
		return -EIO;
	table_block = ext2_get32(group_desc + 8);
	if (!table_block || table_block >= vol->blocks_count)
		return -EIO;

	inode_offset = (u64)table_block * vol->block_size +
		       (u64)index * vol->inode_size;
	if (ext2_write_bytes(vol, inode_offset, raw, vol->inode_size) < 0)
		return -EIO;
	return 0;
}

int ext2_inode_load(struct ext2_volume *vol, u32 ino,
			   struct ext2_node *node, u8 *raw)
{
	u32 i;

	if (ext2_read_inode(vol, ino, raw) < 0)
		return -EIO;
	memset(node, 0, sizeof(*node));
	node->volume = vol;
	node->ino = ino;
	node->mode = ext2_get16(raw);
	if (S_ISREG(node->mode) && ext2_get32(raw + 108))
		return -EFBIG;
	node->uid = ext2_get16(raw + 2);
	node->gid = ext2_get16(raw + 24);
	if (vol->inode_size >= 124) {
		node->uid |= (u32)ext2_get16(raw + 120) << 16;
		node->gid |= (u32)ext2_get16(raw + 122) << 16;
	}
	node->size = ext2_get32(raw + 4);
	node->file_acl = ext2_get32(raw + 104);
	for (i = 0; i < ARRAY_SIZE(node->blocks); i++)
		node->blocks[i] = ext2_get32(raw + 40 + i * 4);

	return 0;
}

int ext2_xattr_find(struct ext2_volume *vol, u32 block_no,
		    const char *name, u8 **buffer, u8 **entry_out)
{
	u8 *block;
	u32 offset;
	size_t name_len = strlen(name);

	if (!block_no || block_no >= vol->blocks_count)
		return -EINVAL;
	block = kmalloc(vol->block_size);
	if (!block)
		return -ENOMEM;
	if (ext2_read_bytes(vol, (u64)block_no * vol->block_size, block,
			    vol->block_size) < 0) {
		kfree(block);
		return -EIO;
	}
	if (ext2_get32(block) != EXT2_XATTR_MAGIC || ext2_get32(block + 8) != 1) {
		kfree(block);
		return -ENOTSUP;
	}

	for (offset = EXT2_XATTR_HEADER_SIZE; offset + 16 <= vol->block_size;) {
		u8 name_len_entry = block[offset];
		u8 name_index = block[offset + 1];
		u32 entry_size;

		if (!name_len_entry)
			break;
		entry_size = ALIGN(16 + name_len_entry, 4);
		if (entry_size > vol->block_size - offset) {
			kfree(block);
			return -EIO;
		}
		if (name_index == EXT2_XATTR_INDEX_SECURITY &&
		    name_len_entry == name_len &&
		    !memcmp(block + offset + 16, name, name_len)) {
			*buffer = block;
			*entry_out = block + offset;
			return 0;
		}
		offset += entry_size;
	}
	*buffer = block;
	*entry_out = NULL;
	return 0;
}

static void ext2_decode_label(const u8 *value, u32 value_len,
			      char *label, size_t label_size)
{
	char context[128];
	char *first;
	char *second;
	char *third;
	size_t type_len;

	if (!value_len || value_len >= sizeof(context)) {
		label[0] = '\0';
		return;
	}
	memcpy(context, value, value_len);
	context[value_len] = '\0';
	first = strchr(context, ':');
	second = first ? strchr(first + 1, ':') : NULL;
	third = second ? strchr(second + 1, ':') : NULL;
	if (!second || !third) {
		if (value_len >= label_size) {
			label[0] = '\0';
			return;
		}
		memcpy(label, context, value_len + 1);
		return;
	}
	type_len = (size_t)(third - (second + 1));
	if (!type_len || type_len >= label_size) {
		label[0] = '\0';
		return;
	}
	memcpy(label, second + 1, type_len);
	label[type_len] = '\0';
}

void ext2_load_label(struct ext2_volume *vol, u32 file_acl,
		     char *label, size_t label_size)
{
	u8 *block;
	u8 *entry;
	u32 value_offset;
	u32 value_size;
	int ret;

	strncpy(label, "unlabeled_t", label_size - 1);
	label[label_size - 1] = '\0';
	if (!file_acl)
		return;
	ret = ext2_xattr_find(vol, file_acl, "ironos", &block, &entry);
	if (ret < 0 || !entry) {
		if (ret == 0)
			kfree(block);
		return;
	}
	value_offset = ext2_get16(entry + 2);
	value_size = ext2_get32(entry + 8);
	if (!ext2_get32(entry + 4) && value_offset <= vol->block_size &&
	    value_size <= vol->block_size - value_offset)
		ext2_decode_label(block + value_offset, value_size,
				  label, label_size);
	kfree(block);
}

int ext2_map_block(struct ext2_node *node, u32 logical, u32 *physical)
{
	struct ext2_volume *vol = node->volume;

	if (logical < 12) {
		*physical = node->blocks[logical];
	} else {
		u32 indirect_index = logical - 12;

		if (indirect_index >= vol->block_size / sizeof(u32) ||
		    !node->blocks[12] ||
		    node->blocks[12] >= vol->blocks_count)
			return -EFBIG;
		if (ext2_read_bytes(vol,
				    (u64)node->blocks[12] * vol->block_size +
				    (u64)indirect_index * sizeof(u32),
				    physical, sizeof(*physical)) < 0)
			return -EIO;
	}
	if (*physical >= vol->blocks_count)
		return -EIO;
	return 0;
}

ssize_t ext2_read_node(struct ext2_node *node, void *buffer,
			      size_t count, u64 position)
{
	u8 *out = buffer;
	struct ext2_volume *vol = node->volume;
	size_t remaining;

	if (position >= node->size)
		return 0;
	remaining = node->size - (size_t)position;
	if (count > remaining)
		count = remaining;
	remaining = count;

	while (remaining) {
		u32 logical = (u32)(position / vol->block_size);
		u32 in_block = (u32)(position % vol->block_size);
		u32 physical;
		size_t chunk = vol->block_size - in_block;
		int ret;

		if (chunk > remaining)
			chunk = remaining;
		ret = ext2_map_block(node, logical, &physical);
		if (ret < 0)
			return ret;
		if (!physical) {
			memset(out, 0, chunk);
		} else if (ext2_read_bytes(vol,
					   (u64)physical * vol->block_size + in_block,
					   out, chunk) < 0) {
			return -EIO;
		}
		out += chunk;
		position += chunk;
		remaining -= chunk;
	}
	return (ssize_t)count;
}

