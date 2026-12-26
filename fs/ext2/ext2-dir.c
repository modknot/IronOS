/* SPDX-License-Identifier: GPL-2.0 */
#include "ext2-internal.h"

static int ext2_add_dir_entry(struct ext2_node *directory, const char *name,
			      u32 child_ino, u8 file_type)
{
	struct ext2_volume *vol = directory->volume;
	struct ext2_node current;
	u8 raw[EXT2_INODE_BYTES_MAX];
	u8 *block;
	size_t name_len = strlen(name);
	u32 position = 0;
	u32 required = (u32)ALIGN(8 + name_len, 4);
	int ret = -ENOSPC;

	if (!name_len || name_len > NAME_MAX || required > vol->block_size)
		return -EINVAL;
	if (ext2_inode_load(vol, directory->ino, &current, raw) < 0)
		return -EIO;
	block = kmalloc(vol->block_size);
	if (!block)
		return -ENOMEM;

	while (position < current.size) {
		u32 physical;
		u32 block_bytes = current.size - position;
		u32 offset;

		if (block_bytes > vol->block_size)
			block_bytes = vol->block_size;
		if (ext2_map_block(&current, position / vol->block_size,
				   &physical) < 0 || !physical ||
		    ext2_read_bytes(vol, (u64)physical * vol->block_size,
				    block, vol->block_size) < 0) {
			ret = -EIO;
			break;
		}
		for (offset = 0; offset + 8 <= block_bytes;) {
			u32 old_ino = ext2_get32(block + offset);
			u16 record_len = ext2_get16(block + offset + 4);
			u8 old_name_len = block[offset + 6];
			u32 used;
			u32 available;
			u32 insert_at;

			if (record_len < 8 || record_len > block_bytes - offset ||
			    old_name_len > record_len - 8) {
				ret = -EIO;
				goto out;
			}
			if (old_ino && old_name_len == name_len &&
			    !memcmp(block + offset + 8, name, name_len)) {
				ret = -EEXIST;
				goto out;
			}
			used = old_ino ? (u32)ALIGN(8 + old_name_len, 4) : 0;
			available = old_ino ? record_len - used : record_len;
			if (available >= required) {
				if (old_ino) {
					ext2_put16(block + offset + 4, (u16)used);
					insert_at = offset + used;
					record_len -= (u16)used;
				} else {
					insert_at = offset;
				}
				memset(block + insert_at, 0, record_len);
				ext2_put32(block + insert_at, child_ino);
				ext2_put16(block + insert_at + 4, (u16)record_len);
				block[insert_at + 6] = (u8)name_len;
				block[insert_at + 7] = file_type;
				memcpy(block + insert_at + 8, name, name_len);
				ret = ext2_write_bytes(vol,
						       (u64)physical *
						       vol->block_size,
						       block, vol->block_size);
				goto out;
			}
			offset += record_len;
		}
		position += block_bytes;
	}
out:
	kfree(block);
	return ret;
}

static struct inode *ext2_create_common(struct inode *dir, const char *name,
					int is_directory)
{
	struct ext2_node *parent = dir->private;
	struct security_cred *cred = security_current_cred();
	struct ext2_volume *vol;
	struct inode *existing;
	struct ext2_node parent_node;
	struct inode *created;
	u8 raw[EXT2_INODE_BYTES_MAX];
	u8 *zero_block = NULL;
	u32 ino;
	u32 data_block = 0;
	u16 mode;
	u32 uid;
	u32 gid;
	u16 links;
	u16 file_type;
	int transaction;
	int ret;

	if (!parent || !cred || !S_ISDIR(dir->mode))
		return NULL;
	vol = parent->volume;
	if (vol->inode_size > sizeof(raw))
		return NULL;
	existing = ext2_lookup(dir, name);
	if (existing) {
		kfree(existing->private);
		kfree(existing);
		return NULL;
	}

	transaction = ext2_tx_begin(vol);
	if (transaction < 0)
		return NULL;
	ret = ext2_alloc_inode(vol, is_directory, &ino);
	if (ret < 0)
		goto failed;
	memset(raw, 0, sizeof(raw));
	mode = (is_directory ? S_IFDIR | 0755 : S_IFREG | 0644) &
	       (u16)~security_current_umask();
	if (is_directory && (dir->mode & S_ISGID))
		mode |= S_ISGID;
	uid = cred->uid;
	gid = (dir->mode & S_ISGID) ? dir->gid : cred->gid;
	links = is_directory ? 2 : 1;
	file_type = is_directory ? 2 : 1;
	ext2_put16(raw, mode);
	ext2_put16(raw + 2, (u16)uid);
	ext2_put16(raw + 24, (u16)gid);
	ext2_put16(raw + 26, links);
	if (vol->inode_size >= 124) {
		ext2_put16(raw + 120, (u16)(uid >> 16));
		ext2_put16(raw + 122, (u16)(gid >> 16));
	} else if (uid > 0xffff || gid > 0xffff) {
		ret = -EINVAL;
		goto failed;
	}

	if (is_directory) {
		zero_block = kzalloc(vol->block_size);
		if (!zero_block) {
			ret = -ENOMEM;
			goto failed;
		}
		ret = ext2_alloc_block(vol, &data_block);
		if (ret < 0)
			goto failed;
		ext2_put32(raw + 4, vol->block_size);
		ext2_put32(raw + 28, vol->block_size / BLOCK_SECTOR_SIZE);
		ext2_put32(raw + 40, data_block);
		ext2_put32(zero_block, ino);
		ext2_put16(zero_block + 4, 12);
		zero_block[6] = 1;
		zero_block[7] = 2;
		zero_block[8] = '.';
		ext2_put32(zero_block + 12, parent->ino);
		ext2_put16(zero_block + 16, (u16)(vol->block_size - 12));
		zero_block[18] = 2;
		zero_block[19] = 2;
		zero_block[20] = '.';
		zero_block[21] = '.';
		ret = ext2_write_bytes(vol,
				       (u64)data_block * vol->block_size,
				       zero_block, vol->block_size);
		if (ret < 0)
			goto failed;
	}
	ret = ext2_write_inode(vol, ino, raw);
	if (ret < 0)
		goto failed;
	if (ext2_inode_load(vol, parent->ino, &parent_node, raw) < 0) {
		ret = -EIO;
		goto failed;
	}
	ret = ext2_add_dir_entry(&parent_node, name, ino, (u8)file_type);
	if (ret < 0)
		goto failed;
	if (is_directory) {
		if (ext2_read_inode(vol, parent->ino, raw) < 0) {
			ret = -EIO;
			goto failed;
		}
		ext2_put16(raw + 26, (u16)(ext2_get16(raw + 26) + 1));
		ret = ext2_write_inode(vol, parent->ino, raw);
		if (ret < 0)
			goto failed;
	}
	ret = ext2_tx_end(vol, transaction, 0);
	transaction = 0;
	if (ret < 0)
		goto failed_no_tx;

	created = ext2_make_inode(vol, ino, dir);
	if (!created)
		return NULL;
	if (dir->label[0] && strcmp(dir->label, "unlabeled_t")) {
		ret = ext2_set_label(created, dir->label);
		if (ret < 0) {
			printk("ext2: created inode %u without inherited label (%s)\n",
			       ino, strerror(ret));
		}
	}
	kfree(zero_block);
	return created;

failed:
	printk("ext2: create '%s' failed (%d)\n", name, ret);
	(void)ext2_tx_end(vol, transaction, ret);
failed_no_tx:
	if (zero_block)
		kfree(zero_block);
	return NULL;
}

struct inode *ext2_create(struct inode *dir, const char *name)
{
	return ext2_create_common(dir, name, 0);
}

struct inode *ext2_mkdir(struct inode *dir, const char *name)
{
	return ext2_create_common(dir, name, 1);
}

struct inode *ext2_symlink(struct inode *dir, const char *name,
			   const char *target)
{
	struct ext2_node *parent = dir->private;
	struct security_cred *cred = security_current_cred();
	struct ext2_volume *vol;
	struct inode *existing;
	struct ext2_node parent_node;
	struct inode *created;
	u8 raw[EXT2_INODE_BYTES_MAX];
	u8 *block = NULL;
	size_t len;
	u32 ino;
	u32 data_block = 0;
	u16 uid;
	u16 gid;
	int transaction;
	int ret;

	if (!parent || !cred || !S_ISDIR(dir->mode) || !target || !target[0])
		return NULL;
	vol = parent->volume;
	len = strlen(target);
	if (vol->inode_size > sizeof(raw) || len + 1 > vol->block_size)
		return NULL;
	existing = ext2_lookup(dir, name);
	if (existing) {
		kfree(existing->private);
		kfree(existing);
		return NULL;
	}
	transaction = ext2_tx_begin(vol);
	if (transaction < 0)
		return NULL;
	ret = ext2_alloc_inode(vol, 0, &ino);
	if (ret < 0)
		goto failed;
	ret = ext2_alloc_block(vol, &data_block);
	if (ret < 0)
		goto failed;
	block = kzalloc(vol->block_size);
	if (!block) {
		ret = -ENOMEM;
		goto failed;
	}
	memcpy(block, target, len);
	ret = ext2_write_bytes(vol, (u64)data_block * vol->block_size, block,
			       vol->block_size);
	kfree(block);
	block = NULL;
	if (ret < 0)
		goto failed;
	memset(raw, 0, sizeof(raw));
	uid = (u16)cred->uid;
	gid = (dir->mode & S_ISGID) ? dir->gid : cred->gid;
	ext2_put16(raw, S_IFLNK | 0777);
	ext2_put16(raw + 2, uid);
	ext2_put16(raw + 24, gid);
	ext2_put32(raw + 4, (u32)len);
	ext2_put16(raw + 26, 1);
	ext2_put32(raw + 28, vol->block_size / BLOCK_SECTOR_SIZE);
	ext2_put32(raw + 40, data_block);
	if (vol->inode_size >= 124) {
		ext2_put16(raw + 120, (u16)(uid >> 16));
		ext2_put16(raw + 122, (u16)(gid >> 16));
	}
	if (cred->uid > 0xffff || cred->gid > 0xffff) {
		if (vol->inode_size < 124) {
			ret = -EINVAL;
			goto failed;
		}
	}
	ret = ext2_write_inode(vol, ino, raw);
	if (ret < 0)
		goto failed;
	if (ext2_inode_load(vol, parent->ino, &parent_node, raw) < 0) {
		ret = -EIO;
		goto failed;
	}
	ret = ext2_add_dir_entry(&parent_node, name, ino, 7);
	if (ret < 0)
		goto failed;
	ret = ext2_tx_end(vol, transaction, 0);
	transaction = 0;
	if (ret < 0)
		goto failed_no_tx;
	created = ext2_make_inode(vol, ino, dir);
	if (!created)
		return NULL;
	if (dir->label[0] && strcmp(dir->label, "unlabeled_t"))
		(void)ext2_set_label(created, dir->label);
	return created;

failed:
	printk("ext2: symlink '%s' failed (%d)\n", name, ret);
	(void)ext2_tx_end(vol, transaction, ret);
failed_no_tx:
	if (block)
		kfree(block);
	return NULL;
}

static int ext2_remove_dir_entry(struct ext2_node *directory,
				 const char *name)
{
	struct ext2_volume *vol = directory->volume;
	struct ext2_node current;
	u8 raw[EXT2_INODE_BYTES_MAX];
	u8 *block;
	u32 position = 0;
	size_t name_len = strlen(name);
	int ret = -ENOENT;

	if (ext2_inode_load(vol, directory->ino, &current, raw) < 0)
		return -EIO;
	block = kmalloc(vol->block_size);
	if (!block)
		return -ENOMEM;
	while (position < current.size) {
		u32 physical;
		u32 block_bytes = current.size - position;
		u32 offset;
		u32 previous_offset = 0xffffffffU;

		if (block_bytes > vol->block_size)
			block_bytes = vol->block_size;
		if (ext2_map_block(&current, position / vol->block_size,
				   &physical) < 0 || !physical ||
		    ext2_read_bytes(vol, (u64)physical * vol->block_size,
				    block, vol->block_size) < 0) {
			ret = -EIO;
			break;
		}
		for (offset = 0; offset + 8 <= block_bytes;) {
			u32 child_ino = ext2_get32(block + offset);
			u16 record_len = ext2_get16(block + offset + 4);
			u8 entry_name_len = block[offset + 6];

			if (record_len < 8 || record_len > block_bytes - offset ||
			    entry_name_len > record_len - 8) {
				ret = -EIO;
				goto out;
			}
			if (child_ino && entry_name_len == name_len &&
			    !memcmp(block + offset + 8, name, name_len)) {
				if (previous_offset != 0xffffffffU) {
					u16 previous_len =
						ext2_get16(block + previous_offset + 4);

					ext2_put16(block + previous_offset + 4,
					      (u16)(previous_len + record_len));
				} else {
					ext2_put32(block + offset, 0);
				}
				ret = ext2_write_bytes(vol,
						       (u64)physical *
						       vol->block_size,
						       block, vol->block_size);
				goto out;
			}
			previous_offset = offset;
			offset += record_len;
		}
		position += block_bytes;
	}
out:
	kfree(block);
	return ret;
}

static int ext2_mark_nonempty(const char *name, void *arg)
{
	int *nonempty = arg;

	if (strcmp(name, ".") && strcmp(name, "..")) {
		*nonempty = 1;
		return 1;
	}
	return 0;
}

int ext2_unlink(struct inode *dir, const char *name)
{
	struct ext2_node *parent = dir->private;
	struct inode *target;
	struct ext2_node *node;
	struct ext2_volume *vol;
	u8 raw[EXT2_INODE_BYTES_MAX];
	u8 parent_raw[EXT2_INODE_BYTES_MAX];
	u8 super[1024];
	u8 *indirect = NULL;
	u32 first_ino;
	u32 links;
	u32 i;
	int is_directory;
	int nonempty = 0;
	int transaction;
	int ret;

	if (!parent || !name || !name[0] || strchr(name, '/') ||
	    !strcmp(name, ".") || !strcmp(name, ".."))
		return -EINVAL;
	target = ext2_lookup(dir, name);
	if (!target)
		return -ENOENT;
	node = target->private;
	vol = parent->volume;
	is_directory = S_ISDIR(target->mode);
	if (ext2_read_bytes(vol, 1024, super, sizeof(super)) < 0) {
		ret = -EIO;
		goto release_target;
	}
	first_ino = ext2_get32(super + 84);
	if (!first_ino)
		first_ino = 11;
	if (node->ino == parent->ino || node->ino < first_ino) {
		ret = -EPERM;
		goto release_target;
	}
	if (is_directory) {
		ret = ext2_readdir(target, ext2_mark_nonempty, &nonempty);
		if (ret < 0)
			goto release_target;
		if (nonempty) {
			ret = -ENOTEMPTY;
			goto release_target;
		}
	}
	if (ext2_read_inode(vol, node->ino, raw) < 0) {
		ret = -EIO;
		goto release_target;
	}
	links = ext2_get16(raw + 26);
	if (!links) {
		ret = -EIO;
		goto release_target;
	}
	transaction = ext2_tx_begin(vol);
	if (transaction < 0) {
		ret = transaction;
		goto release_target;
	}
	ret = ext2_remove_dir_entry(parent, name);
	if (ret < 0)
		goto failed;
	if (is_directory) {
		if (ext2_read_inode(vol, parent->ino, parent_raw) < 0) {
			ret = -EIO;
			goto failed;
		}
		if (!ext2_get16(parent_raw + 26)) {
			ret = -EIO;
			goto failed;
		}
		ext2_put16(parent_raw + 26, (u16)(ext2_get16(parent_raw + 26) - 1));
		if (ext2_write_inode(vol, parent->ino, parent_raw) < 0) {
			ret = -EIO;
			goto failed;
		}
	}
	if (!is_directory && links > 1) {
		ext2_put16(raw + 26, (u16)(links - 1));
		ret = ext2_write_inode(vol, node->ino, raw);
		if (ret < 0)
			goto failed;
		ret = ext2_tx_end(vol, transaction, 0);
		goto release_target;
	}
	ext2_put16(raw + 26, 0);
	if (ext2_write_inode(vol, node->ino, raw) < 0) {
		ret = -EIO;
		goto failed;
	}
	for (i = 0; i < 12; i++) {
		u32 block = ext2_get32(raw + 40 + i * 4);

		if (block && (ret = ext2_free_block(vol, block)) < 0)
			goto failed;
	}
	if (ext2_get32(raw + 88)) {
		indirect = kmalloc(vol->block_size);
		if (!indirect) {
			ret = -ENOMEM;
			goto failed;
		}
		if (ext2_read_bytes(vol, (u64)ext2_get32(raw + 88) *
				    vol->block_size, indirect,
				    vol->block_size) < 0) {
			ret = -EIO;
			goto failed;
		}
		for (i = 0; i < vol->block_size / sizeof(u32); i++) {
			u32 block = ext2_get32(indirect + i * sizeof(u32));

			if (block && (ret = ext2_free_block(vol, block)) < 0)
				goto failed;
		}
		ret = ext2_free_block(vol, ext2_get32(raw + 88));
		if (ret < 0)
			goto failed;
	}
	if (ext2_get32(raw + 104)) {
		ret = ext2_free_block(vol, ext2_get32(raw + 104));
		if (ret < 0)
			goto failed;
	}
	ret = ext2_free_inode(vol, node->ino, is_directory);
	if (ret < 0)
		goto failed;
	ret = ext2_tx_end(vol, transaction, 0);
	if (indirect)
		kfree(indirect);
	goto release_target;

failed:
	(void)ext2_tx_end(vol, transaction, ret);
	if (indirect)
		kfree(indirect);
release_target:
	if (target->private)
		kfree(target->private);
	kfree(target);
	return ret;
}

static int ext2_update_dotdot(struct ext2_volume *vol, u32 dir_ino,
			      u32 parent_ino)
{
	struct ext2_node current;
	u8 raw[EXT2_INODE_BYTES_MAX];
	u8 *block;
	u32 position = 0;
	int ret = -ENOENT;

	if (ext2_inode_load(vol, dir_ino, &current, raw) < 0)
		return -EIO;
	block = kmalloc(vol->block_size);
	if (!block)
		return -ENOMEM;
	while (position < current.size) {
		u32 physical;
		u32 block_bytes = current.size - position;
		u32 offset;

		if (block_bytes > vol->block_size)
			block_bytes = vol->block_size;
		if (ext2_map_block(&current, position / vol->block_size,
				   &physical) < 0 || !physical ||
		    ext2_read_bytes(vol, (u64)physical * vol->block_size,
				    block, vol->block_size) < 0) {
			ret = -EIO;
			break;
		}
		for (offset = 0; offset + 8 <= block_bytes;) {
			u32 child_ino = ext2_get32(block + offset);
			u16 record_len = ext2_get16(block + offset + 4);
			u8 name_len = block[offset + 6];

			if (record_len < 8 || record_len > block_bytes - offset ||
			    name_len > record_len - 8) {
				ret = -EIO;
				goto out;
			}
			if (child_ino && name_len == 2 &&
			    block[offset + 8] == '.' &&
			    block[offset + 9] == '.') {
				ext2_put32(block + offset, parent_ino);
				ret = ext2_write_bytes(vol,
						       (u64)physical *
						       vol->block_size,
						       block, vol->block_size);
				goto out;
			}
			offset += record_len;
		}
		position += block_bytes;
	}
out:
	kfree(block);
	return ret;
}

int ext2_rename(struct inode *old_dir, const char *old_name,
		struct inode *new_dir, const char *new_name)
{
	struct ext2_node *old_parent = old_dir->private;
	struct ext2_node *new_parent = new_dir->private;
	struct inode *target = NULL;
	struct inode *existing = NULL;
	struct ext2_node *node;
	struct ext2_volume *vol;
	u8 parent_raw[EXT2_INODE_BYTES_MAX];
	u8 super[1024];
	u32 first_ino;
	int is_directory;
	int transaction;
	int ret;

	if (!old_parent || !new_parent ||
	    old_parent->volume != new_parent->volume)
		return -EXDEV;
	if (!old_name || !*old_name || !new_name || !*new_name ||
	    strchr(old_name, '/') || strchr(new_name, '/') ||
	    !strcmp(old_name, ".") || !strcmp(old_name, "..") ||
	    !strcmp(new_name, ".") || !strcmp(new_name, ".."))
		return -EINVAL;
	vol = old_parent->volume;
	target = ext2_lookup(old_dir, old_name);
	if (!target)
		return -ENOENT;
	node = target->private;
	is_directory = S_ISDIR(target->mode);
	if (ext2_read_bytes(vol, 1024, super, sizeof(super)) < 0) {
		ret = -EIO;
		goto out_release;
	}
	first_ino = ext2_get32(super + 84);
	if (!first_ino)
		first_ino = 11;
	if (node->ino == old_parent->ino || node->ino < first_ino) {
		ret = -EPERM;
		goto out_release;
	}
	existing = ext2_lookup(new_dir, new_name);
	if (existing) {
		ret = -EEXIST;
		goto out_release;
	}
	transaction = ext2_tx_begin(vol);
	if (transaction < 0) {
		ret = transaction;
		goto out_release;
	}
	ret = ext2_remove_dir_entry(old_parent, old_name);
	if (ret < 0)
		goto failed;
	ret = ext2_add_dir_entry(new_parent, new_name, node->ino,
				 is_directory ? 2 : 1);
	if (ret < 0)
		goto failed;
	if (is_directory && old_parent->ino != new_parent->ino) {
		ret = ext2_update_dotdot(vol, node->ino, new_parent->ino);
		if (ret < 0)
			goto failed;
		if (ext2_read_inode(vol, old_parent->ino, parent_raw) < 0) {
			ret = -EIO;
			goto failed;
		}
		if (!ext2_get16(parent_raw + 26)) {
			ret = -EIO;
			goto failed;
		}
		ext2_put16(parent_raw + 26,
			   (u16)(ext2_get16(parent_raw + 26) - 1));
		if (ext2_write_inode(vol, old_parent->ino, parent_raw) < 0) {
			ret = -EIO;
			goto failed;
		}
		if (ext2_read_inode(vol, new_parent->ino, parent_raw) < 0) {
			ret = -EIO;
			goto failed;
		}
		ext2_put16(parent_raw + 26,
			   (u16)(ext2_get16(parent_raw + 26) + 1));
		if (ext2_write_inode(vol, new_parent->ino, parent_raw) < 0) {
			ret = -EIO;
			goto failed;
		}
	} else if (!is_directory && old_parent->ino == new_parent->ino) {
		/* Nothing else changes for a plain same-directory rename. */
	}
	ret = ext2_tx_end(vol, transaction, 0);
	goto out_release;

failed:
	(void)ext2_tx_end(vol, transaction, ret);
out_release:
	if (target && target->private)
		kfree(target->private);
	kfree(target);
	if (existing && existing->private)
		kfree(existing->private);
	kfree(existing);
	return ret;
}

int ext2_set_label(struct inode *inode, const char *label)
{
	struct ext2_node *node = inode->private;
	u8 raw[EXT2_INODE_BYTES_MAX];
	u8 *xattr = NULL;
	u8 *entry = NULL;
	char context[SECURITY_LABEL_MAX + 1];
	size_t context_len = strlen(label);
	u32 xattr_block;
	u32 value_offset;
	int transaction;
	int ret;

	if (!node || context_len > SECURITY_LABEL_MAX)
		return -EINVAL;
	if (!(node->volume->feature_compat & EXT2_FEATURE_COMPAT_EXT_ATTR))
		return -ENOTSUP;
	memcpy(context, label, context_len + 1);
	if (ext2_read_inode(node->volume, node->ino, raw) < 0)
		return -EIO;

	transaction = ext2_tx_begin(node->volume);
	if (transaction < 0)
		return transaction;
	if (node->file_acl) {
		ret = ext2_xattr_find(node->volume, node->file_acl,
				      "ironos", &xattr, &entry);
		if (ret < 0)
			goto finish;
		if (!entry || ext2_get32(xattr + 4) != 1 || ext2_get32(entry + 4)) {
			ret = -ENOTSUP;
			goto finish;
		}
		value_offset = ext2_get16(entry + 2);
		if (value_offset > node->volume->block_size ||
		    ext2_get32(entry + 8) >
		    node->volume->block_size - value_offset) {
			ret = -EIO;
			goto finish;
		}
		{
			u32 entry_end = (u32)(entry - xattr) + 16 +
					ALIGN(entry[0], 4);
			u32 new_offset = node->volume->block_size -
					 (u32)ALIGN(context_len, 4);

			if (new_offset < entry_end) {
				ret = -ENOSPC;
				goto finish;
			}
			memset(xattr + value_offset, 0, ext2_get32(entry + 8));
			memset(xattr + new_offset, 0,
			       node->volume->block_size - new_offset);
			memcpy(xattr + new_offset, context, context_len);
			ext2_put16(entry + 2, (u16)new_offset);
			ext2_put32(entry + 8, (u32)context_len);
		}
		if (ext2_write_bytes(node->volume,
				     (u64)node->file_acl *
				     node->volume->block_size,
				     xattr, node->volume->block_size) < 0) {
			ret = -EIO;
			goto finish;
		}
		ret = 0;
		goto finish;
	}

	ret = ext2_alloc_block(node->volume, &xattr_block);
	if (ret < 0)
		goto finish;
	if (!xattr) {
		xattr = kzalloc(node->volume->block_size);
		if (!xattr) {
			ret = -ENOMEM;
			goto finish;
		}
	}
	value_offset = node->volume->block_size -
		       (u32)ALIGN(context_len, 4);
	ext2_put32(xattr, EXT2_XATTR_MAGIC);
	ext2_put32(xattr + 4, 1);
	ext2_put32(xattr + 8, 1);
	xattr[EXT2_XATTR_HEADER_SIZE] = 6;
	xattr[EXT2_XATTR_HEADER_SIZE + 1] = EXT2_XATTR_INDEX_SECURITY;
	ext2_put16(xattr + EXT2_XATTR_HEADER_SIZE + 2, (u16)value_offset);
	ext2_put32(xattr + EXT2_XATTR_HEADER_SIZE + 4, 0);
	ext2_put32(xattr + EXT2_XATTR_HEADER_SIZE + 8, (u32)context_len);
	ext2_put32(xattr + EXT2_XATTR_HEADER_SIZE + 12, 0);
	memcpy(xattr + EXT2_XATTR_HEADER_SIZE + 16, "ironos", 6);
	memcpy(xattr + value_offset, context, context_len);
	ret = ext2_write_bytes(node->volume,
			       (u64)xattr_block * node->volume->block_size,
			       xattr, node->volume->block_size);
	if (ret < 0)
		goto finish;

	ext2_put32(raw + 104, xattr_block);
	ext2_put32(raw + 28, ext2_get32(raw + 28) +
	      node->volume->block_size / BLOCK_SECTOR_SIZE);
	ret = ext2_write_inode(node->volume, node->ino, raw);

finish:
	if (xattr)
		kfree(xattr);
	ret = ext2_tx_end(node->volume, transaction, ret);
	if (ret == 0) {
		if (!node->file_acl)
			node->file_acl = xattr_block;
		strncpy(inode->label, label, sizeof(inode->label) - 1);
	}
	return ret;
}

