/* SPDX-License-Identifier: GPL-2.0 */
#include "exfat-priv.h"

struct exfat_readdir_arg {
	int (*cb)(const char *name, void *arg);
	void *arg;
};

static struct inode *exfat_make_inode(struct exfat_dirent *de, u32 parent_cluster,
				      u32 parent_flags, struct inode *parent);

static struct inode *exfat_vfs_lookup(struct inode *dir, const char *name)
{
	struct exfat_node *node = dir->private;
	struct exfat_dirent de;

	if (!node || !S_ISDIR(dir->mode))
		return NULL;
	if (exfat_dir_lookup(node->first_cluster, node->flags, name, &de) < 0)
		return NULL;
	return exfat_make_inode(&de, node->first_cluster, node->flags, dir);
}

static int exfat_readdir_cb(const char *name, u64 size, u8 attr, void *arg)
{
	struct exfat_readdir_arg *ra = arg;

	(void)size;
	(void)attr;
	return ra->cb(name, ra->arg);
}

static int exfat_vfs_readdir(struct inode *dir,
			     int (*cb)(const char *name, void *arg), void *arg)
{
	struct exfat_node *node = dir->private;
	struct exfat_readdir_arg ra;

	if (!node || !S_ISDIR(dir->mode))
		return -EINVAL;
	ra.cb = cb;
	ra.arg = arg;
	return exfat_dir_iterate(node->first_cluster, node->flags,
				 exfat_readdir_cb, &ra);
}

static ssize_t exfat_vfs_read(struct inode *inode, void *buf, size_t count,
			      u64 pos)
{
	struct exfat_node *node = inode->private;
	int ret;

	if (!node || S_ISDIR(inode->mode))
		return -EISDIR;
	if (pos >= node->size)
		return 0;
	if (pos + count > node->size)
		count = (size_t)(node->size - pos);
	if (!node->first_cluster || !count)
		return 0;
	ret = exfat_read_chain(node->first_cluster, !!(node->flags & 2),
			       pos, buf, (u32)count);
	return ret < 0 ? ret : (ssize_t)count;
}

static ssize_t exfat_vfs_write(struct inode *inode, const void *buf,
			       size_t count, u64 pos)
{
	struct exfat_node *node = inode->private;
	u32 cs = exfat_cluster_size();
	u64 end = pos + count;
	u32 have = 0;
	u32 need;
	int ret;

	if (!node || S_ISDIR(inode->mode))
		return -EISDIR;
	if (!count)
		return 0;
	if (node->flags & 2) {
		ret = exfat_ensure_chain(node);
		if (ret < 0)
			return ret;
	}
	if (node->first_cluster)
		have = (u32)((node->size + cs - 1) / cs);
	if (have == 0)
		have = node->first_cluster ? 1 : 0;
	need = (u32)((end + cs - 1) / cs);
	while (have < need) {
		u32 c;

		if (!node->first_cluster) {
			c = exfat_alloc_cluster();
			if (!c)
				return -ENOSPC;
			if (exfat_zero_cluster(c) < 0) {
				exfat_free_chain(c, 0, 0);
				return -EIO;
			}
			node->first_cluster = c;
		} else {
			int cont = 0;

			ret = exfat_chain_append(node->first_cluster, &cont, &c);
			if (ret < 0)
				return ret;
		}
		node->flags = (u8)((node->flags | 1) & ~2);
		have++;
	}
	ret = exfat_write_chain(node->first_cluster, pos, buf, (u32)count);
	if (ret < 0)
		return ret;
	if (end > node->size)
		node->size = end;
	if (end > inode->size)
		inode->size = end;
	ret = exfat_update_entry(node->dir_cluster, node->dir_flags,
				 node->entry_slot, node->first_cluster,
				 node->size, node->flags);
	return ret < 0 ? ret : (ssize_t)count;
}

static int exfat_vfs_truncate(struct inode *inode, u64 size)
{
	struct exfat_node *node = inode->private;

	if (!node || S_ISDIR(inode->mode))
		return -EISDIR;
	if (size != 0)
		return -EINVAL;
	if (node->first_cluster)
		exfat_free_chain(node->first_cluster, !!(node->flags & 2),
				 node->size);
	node->first_cluster = 0;
	node->size = 0;
	node->flags |= 1;
	node->flags &= (u8)~2;
	inode->size = 0;
	return exfat_update_entry(node->dir_cluster, node->dir_flags,
				 node->entry_slot, 0, 0, node->flags);
}

static struct inode *exfat_vfs_create(struct inode *dir, const char *name)
{
	struct exfat_node *node = dir->private;
	struct exfat_dirent de;

	if (!node || !S_ISDIR(dir->mode))
		return NULL;
	if (exfat_dir_create(node->first_cluster, node->flags, name, 0, &de) < 0)
		return NULL;
	return exfat_make_inode(&de, node->first_cluster, node->flags, dir);
}

static struct inode *exfat_vfs_mkdir(struct inode *dir, const char *name)
{
	struct exfat_node *node = dir->private;
	struct exfat_dirent de;

	if (!node || !S_ISDIR(dir->mode))
		return NULL;
	if (exfat_dir_create(node->first_cluster, node->flags, name,
			     EXFAT_ATTR_DIR, &de) < 0)
		return NULL;
	return exfat_make_inode(&de, node->first_cluster, node->flags, dir);
}

static int exfat_vfs_unlink(struct inode *dir, const char *name)
{
	struct exfat_node *node = dir->private;
	struct exfat_dirent de;
	int ret;

	if (!node || !S_ISDIR(dir->mode))
		return -EINVAL;
	ret = exfat_dir_lookup(node->first_cluster, node->flags, name, &de);
	if (ret < 0)
		return ret;
	return exfat_dir_unlink(node->first_cluster, node->flags, name,
				!!(de.attr & EXFAT_ATTR_DIR));
}

static int exfat_vfs_rename(struct inode *old_dir, const char *old_name,
			    struct inode *new_dir, const char *new_name)
{
	struct exfat_node *old_node = old_dir->private;
	struct exfat_node *new_node = new_dir->private;

	if (!old_node || !new_node || !S_ISDIR(old_dir->mode) ||
	    !S_ISDIR(new_dir->mode))
		return -EINVAL;
	return exfat_dir_rename(old_node->first_cluster, old_node->flags,
				old_name, new_node->first_cluster,
				new_node->flags, new_name);
}

static int exfat_vfs_statfs(struct inode *inode, struct vfs_statfs *out)
{
	(void)inode;
	if (!exfat_mounted || !out)
		return -ENODEV;
	out->block_size = exfat_cluster_size();
	out->total_blocks = exfat_info.cluster_count;
	out->free_blocks = exfat_free_clusters();
	out->fs_type = VFS_FS_EXFAT;
	return 0;
}

static const struct inode_ops exfat_ops = {
	.lookup = exfat_vfs_lookup,
	.readdir = exfat_vfs_readdir,
	.read = exfat_vfs_read,
	.write = exfat_vfs_write,
	.truncate = exfat_vfs_truncate,
	.create = exfat_vfs_create,
	.mkdir = exfat_vfs_mkdir,
	.unlink = exfat_vfs_unlink,
	.rename = exfat_vfs_rename,
	.statfs = exfat_vfs_statfs,
};

static struct inode *exfat_make_inode(struct exfat_dirent *de, u32 parent_cluster,
				      u32 parent_flags, struct inode *parent)
{
	struct inode *inode;
	struct exfat_node *node;

	inode = kzalloc(sizeof(*inode));
	node = kzalloc(sizeof(*node));
	if (!inode || !node) {
		kfree(inode);
		kfree(node);
		return NULL;
	}
	node->dir_cluster = parent_cluster;
	node->dir_flags = parent_flags;
	node->entry_slot = de->entry_slot;
	node->first_cluster = de->first_cluster;
	node->size = de->size;
	node->flags = de->flags;
	node->attr = de->attr;
	node->name_len = de->name_len;
	memcpy(node->name_utf16, de->name_utf16,
	       (size_t)de->name_len * sizeof(u16));
	strncpy(node->name, de->name, NAME_MAX);
	node->name[NAME_MAX] = '\0';

	inode->ino = 0x20000 + ((u64)parent_cluster << 16) + de->entry_slot;
	inode->mode = (de->attr & EXFAT_ATTR_DIR) ?
		      (S_IFDIR | 0755) : (S_IFREG | 0644);
	inode->uid = 0;
	inode->gid = 0;
	strncpy(inode->label, "unlabeled_t", sizeof(inode->label) - 1);
	inode->size = de->size;
	inode->ops = &exfat_ops;
	inode->private = node;
	inode->parent = parent;
	return inode;
}

void exfat_vfs_init(void)
{
	struct inode *root;
	struct exfat_node *node;

	if (!exfat_mounted)
		return;
	root = kzalloc(sizeof(*root));
	node = kzalloc(sizeof(*node));
	if (!root || !node) {
		kfree(root);
		kfree(node);
		printk("exfat: no memory for vfs root\n");
		return;
	}
	node->dir_cluster = exfat_info.root_cluster;
	node->dir_flags = 0;
	node->first_cluster = exfat_info.root_cluster;
	node->flags = 0;
	node->attr = EXFAT_ATTR_DIR;
	node->name[0] = '\0';
	root->ino = 0x20000;
	root->mode = S_IFDIR | 0755;
	root->uid = 0;
	root->gid = 0;
	strncpy(root->label, "unlabeled_t", sizeof(root->label) - 1);
	root->ops = &exfat_ops;
	root->private = node;
	root->parent = ramfs_root();
	if (vfs_mount_dir("exfat", root) < 0) {
		kfree(node);
		kfree(root);
		printk("exfat: could not mount at /exfat\n");
		return;
	}
	printk("exfat: mounted at /exfat\n");
}
