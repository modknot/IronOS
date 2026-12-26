/* SPDX-License-Identifier: GPL-2.0 */
#include "ext2-internal.h"


static int ext2_statfs(struct inode *inode, struct vfs_statfs *out)
{
	struct ext2_node *node = inode->private;
	struct ext2_volume *vol;
	u8 raw[4];

	if (!node || !out)
		return -EINVAL;
	vol = node->volume;
	if (ext2_read_bytes(vol, 1024 + 12, raw, sizeof(raw)) < 0)
		return -EIO;
	out->block_size = vol->block_size;
	out->total_blocks = vol->blocks_count;
	out->free_blocks = ext2_get32(raw);
	out->fs_type = VFS_FS_EXT2;
	return 0;
}

static const struct inode_ops ext2_ops = {
	.lookup = ext2_lookup,
	.readdir = ext2_readdir,
	.read = ext2_read,
	.write = ext2_write,
	.truncate = ext2_truncate,
	.create = ext2_create,
	.mkdir = ext2_mkdir,
	.unlink = ext2_unlink,
	.rename = ext2_rename,
	.setattr = ext2_setattr,
	.set_label = ext2_set_label,
	.statfs = ext2_statfs,
	.readlink = ext2_readlink,
	.symlink = ext2_symlink,
};

struct inode *ext2_make_inode(struct ext2_volume *vol, u32 ino,
				     struct inode *parent)
{
	struct inode *inode;
	struct ext2_node *node;
	u8 raw[EXT2_INODE_BYTES_MAX];

	if (vol->inode_size > sizeof(raw))
		return NULL;
	node = kzalloc(sizeof(*node));
	inode = kzalloc(sizeof(*inode));
	if (!node || !inode) {
		kfree(node);
		kfree(inode);
		return NULL;
	}
	if (ext2_inode_load(vol, ino, node, raw) < 0) {
		kfree(node);
		kfree(inode);
		return NULL;
	}
	inode->ino = ((u64)vol->start_lba << 32) | ino;
	inode->mode = node->mode;
	inode->uid = node->uid;
	inode->gid = node->gid;
	inode->size = node->size;
	inode->ops = &ext2_ops;
	inode->private = node;
	inode->parent = parent;
	ext2_load_label(vol, node->file_acl, inode->label,
			sizeof(inode->label));
	return inode;
}

int ext2_open_volume(struct ext2_volume *vol,
			    const struct partition_info *partition)
{
	u8 super[1024];
	u32 log_block_size;
	u32 incompat;
	u32 revision;
	u32 group_by_blocks;
	u32 group_by_inodes;

	memset(vol, 0, sizeof(*vol));
	vol->start_lba = partition->start_lba;
	vol->sectors = partition->sectors;
	if (vol->start_lba >= block_sectors() ||
	    vol->sectors > block_sectors() - vol->start_lba)
		return -EINVAL;
	if (ext2_read_bytes(vol, 1024, super, sizeof(super)) < 0)
		return -EIO;
	if (ext2_get16(super + 56) != EXT2_SUPER_MAGIC)
		return -EINVAL;

	vol->inodes_count = ext2_get32(super);
	vol->blocks_count = ext2_get32(super + 4);
	vol->first_data_block = ext2_get32(super + 20);
	log_block_size = ext2_get32(super + 24);
	if (log_block_size > 2)
		return -ENOTSUP;
	vol->block_size = 1024U << log_block_size;
	vol->blocks_per_group = ext2_get32(super + 32);
	vol->inodes_per_group = ext2_get32(super + 40);
	revision = ext2_get32(super + 76);
	vol->feature_compat = ext2_get32(super + 92);
	incompat = ext2_get32(super + 96);
	vol->feature_incompat = incompat;
	vol->feature_ro_compat = ext2_get32(super + 100);
	if (revision > 1)
		return -ENOTSUP;
	vol->inode_size = revision ? ext2_get16(super + 88) : 128;
	if (!vol->inode_size)
		vol->inode_size = 128;
	if (vol->inode_size < 128 ||
	    vol->inode_size > EXT2_INODE_BYTES_MAX ||
	    vol->inode_size > vol->block_size ||
	    !vol->blocks_count || !vol->inodes_count ||
	    !vol->blocks_per_group || !vol->inodes_per_group)
		return -EINVAL;
	if (vol->blocks_per_group > vol->block_size * 8 ||
	    vol->inodes_per_group > vol->block_size * 8)
		return -EINVAL;
	if (vol->feature_compat & EXT2_FEATURE_COMPAT_HAS_JOURNAL)
		return -ENOTSUP;
	if (incompat & ~(EXT2_FEATURE_INCOMPAT_FILETYPE))
		return -ENOTSUP;
	if (incompat & (EXT2_FEATURE_INCOMPAT_EXTENTS |
			EXT2_FEATURE_INCOMPAT_64BIT))
		return -ENOTSUP;
	if (vol->feature_ro_compat & ~0x0003U)
		return -ENOTSUP;

	group_by_blocks = DIV_ROUND_UP(vol->blocks_count -
				       vol->first_data_block,
				       vol->blocks_per_group);
	group_by_inodes = DIV_ROUND_UP(vol->inodes_count,
				       vol->inodes_per_group);
	if (group_by_blocks != group_by_inodes)
		return -EINVAL;
	vol->group_count = group_by_blocks;
	if (!vol->group_count ||
	    vol->first_data_block != (vol->block_size == 1024 ? 1U : 0U) ||
	    (u64)vol->blocks_count * vol->block_size >
	    vol->sectors * BLOCK_SECTOR_SIZE)
		return -EINVAL;

	if (vol->sectors >= WAL_RESERVE_SECTORS + 64 &&
	    (u64)vol->blocks_count * vol->block_size <=
	    (vol->sectors - WAL_RESERVE_SECTORS) * BLOCK_SECTOR_SIZE) {
		u64 journal_lba = vol->start_lba + vol->sectors -
				  WAL_RESERVE_SECTORS;

		if (wal_mount(&vol->wal, journal_lba, vol->start_lba) < 0)
			printk("ext2: no WAL journal at LBA %llu (mounted without one)\n",
			       (unsigned long long)journal_lba);
	} else {
		printk("ext2: volume too small for a WAL journal\n");
	}
	return 0;
}

int ext2_wal_ready(void)
{
	return volume_count && wal_ready(&volumes[0].wal);
}

u32 ext2_wal_generation(void)
{
	return volume_count ? wal_generation(&volumes[0].wal) : 0;
}

u32 ext2_wal_recovered(void)
{
	return volume_count ? wal_recovered(&volumes[0].wal) : 0;
}

int ext2_mount_all(void)
{
	int count = part_count();
	u32 mounted = 0;
	int i;

	volume_count = 0;
	for (i = 0; i < count && volume_count < PART_MAX; i++) {
		const struct partition_info *partition = part_get(i);
		struct ext2_volume *vol;
		struct inode *root;
		char mount_name[16];
		int ret;

		if (!partition || partition->fs != PART_FS_EXT2)
			continue;
		vol = &volumes[volume_count];
		ret = ext2_open_volume(vol, partition);
		if (ret < 0) {
			printk("ext2: refusing partition %d (%s)\n",
			       partition->index, strerror(ret));
			continue;
		}
		root = ext2_make_inode(vol, EXT2_ROOT_INO, ramfs_root());
		if (!root || !S_ISDIR(root->mode)) {
			if (root) {
				kfree(root->private);
				kfree(root);
			}
			printk("ext2: invalid root inode on partition %d\n",
			       partition->index);
			continue;
		}
		if (!mounted)
			strcpy(mount_name, "iron");
		else
			snprintf(mount_name, sizeof(mount_name), "ext2%u",
				 (unsigned int)partition->index);
		if (vfs_mount_dir(mount_name, root) < 0) {
			kfree(root->private);
			kfree(root);
			printk("ext2: could not mount at /%s\n", mount_name);
			continue;
		}
		printk("ext2: mounted partition %d at /%s, block size %u\n",
		       partition->index, mount_name, vol->block_size);
		volume_count++;
		mounted++;
	}
	return (int)mounted;
}
