/* SPDX-License-Identifier: GPL-2.0 */
#include "ext2-internal.h"

int ext2_alloc_block(struct ext2_volume *vol, u32 *block_out);

static ssize_t ext2_write_node(struct ext2_node *node, const void *buffer,
			       size_t count, u64 position)
{
	const u8 *in = buffer;
	struct ext2_volume *vol = node->volume;
	u64 end = position + count;
	u64 new_size;
	u32 required_blocks;
	size_t remaining = count;
	struct ext2_node updated;
	u8 raw[EXT2_INODE_BYTES_MAX];
	u8 *zero_block = NULL;
	int transaction;
	int status = 0;
	int ret;

	if (!count)
		return 0;
	if (end < position || end > 0xffffffffULL)
		return -EFBIG;
	new_size = end > node->size ? end : node->size;
	required_blocks = DIV_ROUND_UP((u32)new_size, vol->block_size);
	if (required_blocks > 12 + vol->block_size / sizeof(u32))
		return -EFBIG;
	transaction = ext2_tx_begin(vol);
	if (transaction < 0)
		return transaction;

	if (ext2_read_inode(vol, node->ino, raw) < 0) {
		status = -EIO;
		goto finish;
	}
	updated = *node;
	zero_block = kzalloc(vol->block_size);
	if (!zero_block) {
		status = -ENOMEM;
		goto finish;
	}
	for (u32 logical = 0; logical < required_blocks; logical++) {
		u32 physical = 0;

		if (logical < 12) {
			physical = updated.blocks[logical];
		} else {
			u32 indirect_index = logical - 12;

			if (!updated.blocks[12]) {
				ret = ext2_alloc_block(vol, &updated.blocks[12]);
				if (ret < 0) {
					status = ret;
					goto finish;
				}
				if (ext2_write_bytes(vol,
						     (u64)updated.blocks[12] *
						     vol->block_size,
						     zero_block,
						     vol->block_size) < 0) {
					status = -EIO;
					goto finish;
				}
				ext2_put32(raw + 88, updated.blocks[12]);
				ext2_put32(raw + 28, ext2_get32(raw + 28) +
				      vol->block_size / BLOCK_SECTOR_SIZE);
			}
			if (ext2_read_bytes(vol,
					    (u64)updated.blocks[12] *
					    vol->block_size +
					    (u64)indirect_index * sizeof(u32),
					    &physical, sizeof(physical)) < 0) {
				status = -EIO;
				goto finish;
			}
		}
		if (physical)
			continue;
		ret = ext2_alloc_block(vol, &physical);
		if (ret < 0) {
			status = ret;
			goto finish;
		}
		if (ext2_write_bytes(vol, (u64)physical * vol->block_size,
				     zero_block, vol->block_size) < 0) {
			status = -EIO;
			goto finish;
		}
		if (logical < 12) {
			updated.blocks[logical] = physical;
			ext2_put32(raw + 40 + logical * 4, physical);
		} else {
			u32 indirect_index = logical - 12;

			if (ext2_write_bytes(vol,
					     (u64)updated.blocks[12] *
					     vol->block_size +
					     (u64)indirect_index * sizeof(u32),
					     &physical, sizeof(physical)) < 0) {
				status = -EIO;
				goto finish;
			}
		}
		ext2_put32(raw + 28, ext2_get32(raw + 28) +
		      vol->block_size / BLOCK_SECTOR_SIZE);
	}
	if (position > node->size) {
		u64 gap = position - node->size;
		u64 gap_position = node->size;

		while (gap) {
			u32 logical = (u32)(gap_position / vol->block_size);
			u32 in_block = (u32)(gap_position % vol->block_size);
			u32 physical;
			size_t chunk = vol->block_size - in_block;

			if (chunk > gap)
				chunk = (size_t)gap;
			ret = ext2_map_block(&updated, logical, &physical);
			if (ret < 0 || !physical ||
			    ext2_write_bytes(vol,
					     (u64)physical * vol->block_size +
					     in_block, zero_block, chunk) < 0) {
				status = ret < 0 ? ret : -EIO;
				goto finish;
			}
			gap -= chunk;
			gap_position += chunk;
		}
	}
	while (remaining) {
		u32 logical = (u32)(position / vol->block_size);
		u32 in_block = (u32)(position % vol->block_size);
		u32 physical;
		size_t chunk = vol->block_size - in_block;
		int ret;

		if (chunk > remaining)
			chunk = remaining;
		ret = ext2_map_block(&updated, logical, &physical);
		if (ret < 0) {
			status = ret;
			break;
		}
		if (!physical) {
			status = -EROFS;
			break;
		}
		if (ext2_write_bytes(vol,
				     (u64)physical * vol->block_size + in_block,
				     in, chunk) < 0) {
			status = -EIO;
			break;
		}
		in += chunk;
		position += chunk;
		remaining -= chunk;
	}
	if (!status) {
		ext2_put32(raw + 4, (u32)new_size);
		status = ext2_write_inode(vol, node->ino, raw);
	}
finish:
	if (zero_block)
		kfree(zero_block);
	ret = ext2_tx_end(vol, transaction, status);
	if (ret < 0)
		return ret;
	if (ext2_inode_load(vol, node->ino, node, raw) < 0)
		return -EIO;
	return (ssize_t)count;
}

int ext2_truncate(struct inode *inode, u64 size)
{
	struct ext2_node *node = inode->private;
	struct ext2_volume *vol = node->volume;
	u8 raw[EXT2_INODE_BYTES_MAX];
	struct ext2_node updated;
	u8 *zero_block = 0;
	u32 required_blocks;
	u64 old_size = node->size;
	int transaction;
	int status = 0;
	int ret;

	if (size > 0xffffffffULL)
		return -EFBIG;
	required_blocks = DIV_ROUND_UP((u32)size, vol->block_size);
	if (required_blocks > 12 + vol->block_size / sizeof(u32))
		return -EFBIG;
	transaction = ext2_tx_begin(vol);
	if (transaction < 0)
		return transaction;
	if (ext2_read_inode(vol, node->ino, raw) < 0) {
		status = -EIO;
		goto finish;
	}
	updated = *node;
	if (size > old_size) {
		zero_block = kzalloc(vol->block_size);
		if (!zero_block) {
			status = -ENOMEM;
			goto finish;
		}
		for (u32 logical = 0; logical < required_blocks; logical++) {
			u32 physical = 0;

			if (logical < 12) {
				physical = updated.blocks[logical];
			} else {
				u32 indirect_index = logical - 12;

				if (!updated.blocks[12]) {
					ret = ext2_alloc_block(vol,
							       &updated.blocks[12]);
					if (ret < 0) {
						status = ret;
						goto finish;
					}
					if (ext2_write_bytes(vol,
							     (u64)updated.blocks[12] *
							     vol->block_size,
							     zero_block,
							     vol->block_size) < 0) {
						status = -EIO;
						goto finish;
					}
					ext2_put32(raw + 88, updated.blocks[12]);
					ext2_put32(raw + 28, ext2_get32(raw + 28) +
						    vol->block_size /
						    BLOCK_SECTOR_SIZE);
				}
				if (ext2_read_bytes(vol,
						    (u64)updated.blocks[12] *
						    vol->block_size +
						    (u64)indirect_index * sizeof(u32),
						    &physical, sizeof(physical)) < 0) {
					status = -EIO;
					goto finish;
				}
			}
			if (physical)
				continue;
			ret = ext2_alloc_block(vol, &physical);
			if (ret < 0) {
				status = ret;
				goto finish;
			}
			if (ext2_write_bytes(vol,
					     (u64)physical * vol->block_size,
					     zero_block, vol->block_size) < 0) {
				status = -EIO;
				goto finish;
			}
			if (logical < 12) {
				updated.blocks[logical] = physical;
				ext2_put32(raw + 40 + logical * 4, physical);
			} else {
				u32 indirect_index = logical - 12;

				if (ext2_write_bytes(vol,
						     (u64)updated.blocks[12] *
						     vol->block_size +
						     (u64)indirect_index *
						     sizeof(u32),
						     &physical, sizeof(physical)) < 0) {
					status = -EIO;
					goto finish;
				}
			}
			ext2_put32(raw + 28, ext2_get32(raw + 28) +
				    vol->block_size / BLOCK_SECTOR_SIZE);
		}
		{
			u64 gap = size - old_size;
			u64 gap_position = old_size;

			while (gap) {
				u32 logical = (u32)(gap_position / vol->block_size);
				u32 in_block = (u32)(gap_position % vol->block_size);
				u32 physical;
				size_t chunk = vol->block_size - in_block;

				if (chunk > gap)
					chunk = (size_t)gap;
				ret = ext2_map_block(&updated, logical, &physical);
				if (ret < 0 || !physical ||
				    ext2_write_bytes(vol,
						     (u64)physical * vol->block_size +
						     in_block, zero_block,
						     chunk) < 0) {
					status = ret < 0 ? ret : -EIO;
					goto finish;
				}
				gap -= chunk;
				gap_position += chunk;
			}
		}
	}
	ext2_put32(raw + 4, (u32)size);
	ext2_put32(raw + 108, 0);
	status = ext2_write_inode(vol, node->ino, raw);
finish:
	if (zero_block)
		kfree(zero_block);
	ret = ext2_tx_end(vol, transaction, status);
	if (ret < 0)
		return ret;
	if (ext2_inode_load(vol, node->ino, node, raw) < 0)
		return -EIO;
	node->size = size;
	inode->size = size;
	return 0;
}

struct inode *ext2_make_inode(struct ext2_volume *vol, u32 ino,
				     struct inode *parent);

struct inode *ext2_lookup(struct inode *dir, const char *name)
{
	struct ext2_node *directory = dir->private;
	u8 raw[EXT2_INODE_BYTES_MAX];
	struct ext2_node node;
	u8 *block;
	u32 position = 0;
	size_t name_len = strlen(name);

	if (!directory || !S_ISDIR(directory->mode) ||
	    name_len > NAME_MAX || ext2_inode_load(directory->volume,
						    directory->ino, &node, raw) < 0)
		return NULL;
	block = kmalloc(directory->volume->block_size);
	if (!block)
		return NULL;

	while (position < node.size) {
		u32 physical;
		u32 block_bytes = node.size - position;
		u32 offset;

		if (block_bytes > directory->volume->block_size)
			block_bytes = directory->volume->block_size;
		if (ext2_map_block(&node, position / directory->volume->block_size,
				   &physical) < 0 || !physical ||
		    ext2_read_bytes(directory->volume,
				    (u64)physical * directory->volume->block_size,
				    block, directory->volume->block_size) < 0)
			break;
		for (offset = 0; offset + 8 <= block_bytes;) {
			u32 child_ino = ext2_get32(block + offset);
			u16 record_len = ext2_get16(block + offset + 4);
			u8 entry_name_len = block[offset + 6];

			if (record_len < 8 || record_len > block_bytes - offset ||
			    entry_name_len > record_len - 8)
				goto out;
			if (child_ino && entry_name_len == name_len &&
			    !memcmp(block + offset + 8, name, name_len)) {
				struct inode *result = ext2_make_inode(
					directory->volume, child_ino, dir);

				kfree(block);
				return result;
			}
			offset += record_len;
		}
		position += block_bytes;
	}
out:
	kfree(block);
	return NULL;
}

struct ext2_readdir_context {
	struct ext2_node *node;
	int (*callback)(const char *name, void *arg);
	void *arg;
};

int ext2_readdir(struct inode *dir,
			int (*callback)(const char *name, void *arg), void *arg)
{
	struct ext2_node *private = dir->private;
	u8 raw[EXT2_INODE_BYTES_MAX];
	struct ext2_node node;
	u8 *block;
	u32 position = 0;
	int result = 0;

	if (!private || !S_ISDIR(private->mode))
		return -ENOTDIR;
	if (ext2_inode_load(private->volume, private->ino, &node, raw) < 0)
		return -EIO;
	block = kmalloc(private->volume->block_size);
	if (!block)
		return -ENOMEM;

	while (position < node.size) {
		u32 physical;
		u32 block_bytes = node.size - position;
		u32 offset;

		if (block_bytes > private->volume->block_size)
			block_bytes = private->volume->block_size;
		if (ext2_map_block(&node, position / private->volume->block_size,
				   &physical) < 0 || !physical ||
		    ext2_read_bytes(private->volume,
				    (u64)physical * private->volume->block_size,
				    block, private->volume->block_size) < 0) {
			result = -EIO;
			break;
		}
		for (offset = 0; offset + 8 <= block_bytes;) {
			u32 child_ino = ext2_get32(block + offset);
			u16 record_len = ext2_get16(block + offset + 4);
			u8 entry_name_len = block[offset + 6];
			char entry_name[NAME_MAX + 1];

			if (record_len < 8 || record_len > block_bytes - offset ||
			    entry_name_len > record_len - 8) {
				result = -EIO;
				goto out;
			}
			if (child_ino && entry_name_len) {
				memcpy(entry_name, block + offset + 8,
				       entry_name_len);
				entry_name[entry_name_len] = '\0';
				result = callback(entry_name, arg);
				if (result)
					goto out;
			}
			offset += record_len;
		}
		position += block_bytes;
	}
out:
	kfree(block);
	return result;
}

ssize_t ext2_read(struct inode *inode, void *buffer, size_t count,
			 u64 position)
{
	struct ext2_node *node = inode->private;

	if (!node)
		return -EINVAL;
	if (S_ISDIR(inode->mode))
		return -EISDIR;
	return ext2_read_node(node, buffer, count, position);
}

ssize_t ext2_write(struct inode *inode, const void *buffer,
			  size_t count, u64 position)
{
	struct ext2_node *node = inode->private;

	if (!node)
		return -EINVAL;
	if (S_ISDIR(inode->mode))
		return -EISDIR;
	{
		ssize_t ret = ext2_write_node(node, buffer, count, position);

		if (ret > 0)
			inode->size = node->size;
		return ret;
	}
}

int ext2_setattr(struct inode *inode, u16 mode, u32 uid, u32 gid)
{
	struct ext2_node *node = inode->private;
	u8 raw[EXT2_INODE_BYTES_MAX];
	int transaction;
	int ret;

	if (!node)
		return -EINVAL;
	if (ext2_read_inode(node->volume, node->ino, raw) < 0)
		return -EIO;
	ext2_put16(raw, mode);
	ext2_put16(raw + 2, (u16)uid);
	ext2_put16(raw + 24, (u16)gid);
	if (node->volume->inode_size >= 124) {
		ext2_put16(raw + 120, (u16)(uid >> 16));
		ext2_put16(raw + 122, (u16)(gid >> 16));
	} else if (uid > 0xffff || gid > 0xffff) {
		return -EINVAL;
	}
	transaction = ext2_tx_begin(node->volume);
	if (transaction < 0)
		return transaction;
	ret = ext2_write_inode(node->volume, node->ino, raw);
	ret = ext2_tx_end(node->volume, transaction, ret);
	if (ret < 0)
		return ret;
	inode->mode = mode;
	inode->uid = uid;
	inode->gid = gid;
	node->mode = mode;
	node->uid = uid;
	node->gid = gid;
	return 0;
}


ssize_t ext2_readlink(struct inode *inode, char *buf, size_t size)
{
	struct ext2_node *node = inode ? inode->private : NULL;
	u32 n;

	if (!node || !buf || !S_ISLNK(inode->mode))
		return -EINVAL;
	if (!node->blocks[0])
		return -EIO;
	n = node->size;
	if (n > size)
		n = (u32)size;
	if (!n)
		return 0;
	if (ext2_read_bytes(node->volume,
			    (u64)node->blocks[0] * node->volume->block_size,
			    buf, n) < 0)
		return -EIO;
	return (ssize_t)n;
}
