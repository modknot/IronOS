/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Mounts the FAT root at /disk. Every lookup makes an inode whose private
 * data is the directory cluster, size and 8.3 name.
 */

#include <kernel/errno.h>
#include <kernel/fat32.h>
#include <kernel/fs.h>
#include <kernel/mm.h>
#include <kernel/printk.h>
#include <kernel/string.h>
#include <kernel/types.h>

#include "fat32-priv.h"

#define FAT_ATTR_DIR 0x10

struct fat32_node {
	u32 cluster;
	u32 size;
	u8 attr;
	u32 dir_cluster;
	char name[NAME_MAX + 1];
};

struct readdir_arg {
	int (*cb)(const char *name, void *arg);
	void *arg;
};

static struct inode *fat32_make_inode(u32 cluster, u32 size, u8 attr,
				      u32 dir_cluster, const char *name,
				      struct inode *parent);

static struct inode *fat32_vfs_lookup(struct inode *dir, const char *name)
{
	struct fat32_node *node = dir->private;
	u32 cluster;
	u32 size;
	u8 attr;

	if (!node || !S_ISDIR(dir->mode))
		return NULL;

	if (fat32_lookup(node->cluster, name, &cluster, &size, &attr) < 0)
		return NULL;

	return fat32_make_inode(cluster, size, attr, node->cluster, name, dir);
}

static int fat32_readdir_cb(const char *name, u64 size, u8 attr, void *arg)
{
	struct readdir_arg *ra = arg;

	return ra->cb(name, ra->arg);
}

static int fat32_vfs_readdir(struct inode *dir,
			    int (*cb)(const char *name, void *arg), void *arg)
{
	struct fat32_node *node = dir->private;
	struct readdir_arg ra;

	if (!node)
		return -EINVAL;
	if (!S_ISDIR(dir->mode))
		return -ENOTDIR;

	ra.cb = cb;
	ra.arg = arg;

	return fat32_dir_iterate(node->cluster, fat32_readdir_cb, &ra);
}

static ssize_t fat32_vfs_read(struct inode *inode, void *buf, size_t count,
			     u64 pos)
{
	struct fat32_node *node = inode->private;

	if (!node)
		return -EINVAL;
	if (S_ISDIR(inode->mode))
		return -EISDIR;

	return fat32_read_data(node->cluster, node->size, buf,
			       (u32)count, (u32)pos);
}

static ssize_t fat32_vfs_write(struct inode *inode, const void *buf,
			      size_t count, u64 pos)
{
	struct fat32_node *node = inode->private;
	u32 cluster;
	u32 size;
	u8 attr;
	u32 write_end;
	u32 old_size;
	u32 total_size;
	u8 *tmp;

	if (!node)
		return -EINVAL;
	if (S_ISDIR(inode->mode))
		return -EISDIR;
	if (!count)
		return 0;
	if (pos > 0xffffffffULL || count > 0xffffffffULL)
		return -EFBIG;

	write_end = (u32)pos + (u32)count;
	if (write_end < (u32)pos)
		return -EFBIG;

	old_size = node->size;
	total_size = old_size > write_end ? old_size : write_end;

	tmp = kzalloc(total_size);
	if (!tmp)
		return -ENOMEM;

	if (old_size) {
		int old = fat32_read_data(node->cluster, old_size, tmp,
					  old_size, 0);

		if (old < 0) {
			kfree(tmp);
			return -EIO;
		}
	}

	memcpy(tmp + (u32)pos, buf, count);

	if (fat32_write_entry(node->dir_cluster, node->name, tmp, total_size) < 0) {
		kfree(tmp);
		return -EIO;
	}
	kfree(tmp);

	if (fat32_lookup(node->dir_cluster, node->name, &cluster, &size,
			 &attr) < 0)
		return -EIO;

	node->cluster = cluster;
	node->size = size;
	node->attr = attr;
	inode->size = size;

	return (ssize_t)count;
}

static int fat32_vfs_truncate(struct inode *inode, u64 size)
{
	struct fat32_node *node = inode->private;

	if (!node)
		return -EINVAL;
	if (S_ISDIR(inode->mode))
		return -EISDIR;
	if (size != 0)
		return -EINVAL;

	if (fat32_write_entry(node->dir_cluster, node->name, 0, 0) < 0)
		return -EIO;

	node->cluster = 0;
	node->size = 0;
	inode->size = 0;

	return 0;
}

static struct inode *fat32_vfs_create(struct inode *dir, const char *name)
{
	struct fat32_node *node = dir->private;
	u32 cluster;
	u32 size;
	u8 attr;

	if (!node || !S_ISDIR(dir->mode))
		return NULL;

	if (fat32_write_entry(node->cluster, name, 0, 0) < 0)
		return NULL;

	if (fat32_lookup(node->cluster, name, &cluster, &size, &attr) < 0)
		return NULL;

	return fat32_make_inode(cluster, size, attr, node->cluster, name, dir);
}

static struct inode *fat32_vfs_mkdir(struct inode *dir, const char *name)
{
	struct fat32_node *node = dir->private;
	u32 cluster;
	u32 size;
	u8 attr;

	if (!node || !S_ISDIR(dir->mode))
		return NULL;

	if (fat32_mkdir_entry(node->cluster, name) < 0)
		return NULL;

	if (fat32_lookup(node->cluster, name, &cluster, &size, &attr) < 0)
		return NULL;

	return fat32_make_inode(cluster, size, attr, node->cluster, name, dir);
}

static int fat32_vfs_unlink(struct inode *dir, const char *name)
{
	struct fat32_node *node = dir->private;

	if (!node || !S_ISDIR(dir->mode))
		return -EINVAL;

	return fat32_unlink_entry(node->cluster, name);
}

static int fat32_vfs_rename(struct inode *old_dir, const char *old_name,
			    struct inode *new_dir, const char *new_name)
{
	struct fat32_node *old_node = old_dir->private;
	struct fat32_node *new_node = new_dir->private;

	if (!old_node || !new_node || !S_ISDIR(old_dir->mode) ||
	    !S_ISDIR(new_dir->mode))
		return -EINVAL;
	return fat32_rename_entry(old_node->cluster, old_name,
				  new_node->cluster, new_name);
}

static int fat32_vfs_statfs(struct inode *inode, struct vfs_statfs *out)
{
	(void)inode;
	if (!fat32_mounted || !out)
		return -ENODEV;
	out->block_size = (u64)fat32_info.bytes_per_sector *
			  fat32_info.sectors_per_cluster;
	out->total_blocks = fat32_info.total_clusters;
	out->free_blocks = fat32_free_cluster_count();
	out->fs_type = VFS_FS_FAT32;
	return 0;
}

static const struct inode_ops fat32_ops = {
	.lookup = fat32_vfs_lookup,
	.readdir = fat32_vfs_readdir,
	.read = fat32_vfs_read,
	.write = fat32_vfs_write,
	.truncate = fat32_vfs_truncate,
	.create = fat32_vfs_create,
	.mkdir = fat32_vfs_mkdir,
	.unlink = fat32_vfs_unlink,
	.rename = fat32_vfs_rename,
	.statfs = fat32_vfs_statfs,
};

static struct inode *fat32_make_inode(u32 cluster, u32 size, u8 attr,
				      u32 dir_cluster, const char *name,
				      struct inode *parent)
{
	struct inode *inode;
	struct fat32_node *node;

	inode = kzalloc(sizeof(*inode));
	node = kzalloc(sizeof(*node));
	if (!inode || !node) {
		kfree(inode);
		kfree(node);
		return NULL;
	}

	node->cluster = cluster;
	node->size = size;
	node->attr = attr;
	node->dir_cluster = dir_cluster;
	strncpy(node->name, name, NAME_MAX);
	node->name[NAME_MAX] = '\0';

	inode->ino = 0x10000 + cluster;
	inode->mode = (attr & FAT_ATTR_DIR) ? (S_IFDIR | 0555) : (S_IFREG | 0644);
	inode->uid = 0;
	inode->gid = 0;
	strncpy(inode->label, "unlabeled_t", sizeof(inode->label) - 1);
	inode->size = size;
	inode->ops = &fat32_ops;
	inode->private = node;
	inode->parent = parent;

	return inode;
}

void fat32_vfs_init(void)
{
	const struct fat32_info *fi = fat32_get_info();
	struct inode *root;

	if (!fat32_ready())
		return;

	root = fat32_make_inode(fi->root_cluster, 0, FAT_ATTR_DIR,
				fi->root_cluster, "", ramfs_root());
	if (!root) {
		printk("fat32: no memory for the vfs root\n");
		return;
	}

	if (vfs_mount_dir("disk", root) < 0) {
		printk("fat32: could not mount at /disk\n");
		kfree(root->private);
		kfree(root);
		return;
	}

	printk("fat32: mounted at /disk\n");
}
