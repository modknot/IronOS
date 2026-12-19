/* SPDX-License-Identifier: GPL-2.0 */
/*
 * One mount per NTFS partition. The root inode is the volume pointer plus
 * the MFT record number.
 */

#include <kernel/errno.h>
#include <kernel/fs.h>
#include <kernel/mm.h>
#include <kernel/ntfs.h>
#include <kernel/partition.h>
#include <kernel/printk.h>
#include <kernel/string.h>
#include <kernel/types.h>

struct ntfs_node {
	struct ntfs_volume *vol;
	u64 record;
	int is_dir;
	u64 size;
};

struct ntfs_readdir_arg {
	int (*cb)(const char *name, void *arg);
	void *arg;
};

static struct inode *ntfs_make_inode(struct ntfs_volume *vol, u64 record,
				     int is_dir, u64 size,
				     struct inode *parent);

static struct inode *ntfs_vfs_lookup(struct inode *dir, const char *name)
{
	struct ntfs_node *node = dir->private;
	u64 record;
	u64 size;
	int is_dir;

	if (!node || !node->is_dir)
		return NULL;

	if (ntfs_lookup(node->vol, node->record, name, &record, &size,
			&is_dir) < 0)
		return NULL;

	return ntfs_make_inode(node->vol, record, is_dir, size, dir);
}

static int ntfs_dir_cb(const char *name, u64 size, int is_dir, void *arg)
{
	struct ntfs_readdir_arg *ra = arg;

	(void)size;
	(void)is_dir;
	return ra->cb(name, ra->arg);
}

static int ntfs_vfs_readdir(struct inode *dir,
			   int (*cb)(const char *name, void *arg), void *arg)
{
	struct ntfs_node *node = dir->private;
	struct ntfs_readdir_arg ra;

	if (!node)
		return -EINVAL;
	if (!node->is_dir)
		return -ENOTDIR;

	ra.cb = cb;
	ra.arg = arg;
	return ntfs_readdir(node->vol, node->record, ntfs_dir_cb, &ra);
}

static ssize_t ntfs_vfs_read(struct inode *inode, void *buf, size_t count,
			    u64 pos)
{
	struct ntfs_node *node = inode->private;

	if (!node)
		return -EINVAL;
	if (node->is_dir)
		return -EISDIR;

	return ntfs_read(node->vol, node->record, buf, count, pos);
}

static ssize_t ntfs_vfs_write(struct inode *inode, const void *buf,
			      size_t count, u64 pos)
{
	struct ntfs_node *node = inode->private;
	ssize_t ret;

	if (!node)
		return -EINVAL;
	if (node->is_dir)
		return -EISDIR;

	ret = ntfs_write(node->vol, node->record, buf, count, pos);
	if (ret > 0 && pos + (u64)ret > node->size) {
		node->size = pos + (u64)ret;
		inode->size = node->size;
	}

	return ret;
}

static struct inode *ntfs_vfs_create(struct inode *dir, const char *name)
{
	struct ntfs_node *node = dir->private;
	u64 record;

	if (!node || !node->is_dir)
		return NULL;
	if (ntfs_create(node->vol, node->record, name, 0, &record) < 0)
		return NULL;
	return ntfs_make_inode(node->vol, record, 0, 0, dir);
}

static struct inode *ntfs_vfs_mkdir(struct inode *dir, const char *name)
{
	struct ntfs_node *node = dir->private;
	u64 record;

	if (!node || !node->is_dir)
		return NULL;
	if (ntfs_create(node->vol, node->record, name, 1, &record) < 0)
		return NULL;
	return ntfs_make_inode(node->vol, record, 1, 0, dir);
}

static int ntfs_vfs_unlink(struct inode *dir, const char *name)
{
	struct ntfs_node *node = dir->private;

	if (!node || !node->is_dir)
		return -ENOTDIR;
	return ntfs_unlink(node->vol, node->record, name);
}

static int ntfs_vfs_rename(struct inode *old_dir, const char *old_name,
			   struct inode *new_dir, const char *new_name)
{
	struct ntfs_node *old_node = old_dir->private;
	struct ntfs_node *new_node = new_dir->private;

	if (!old_node || !new_node || !old_node->is_dir || !new_node->is_dir)
		return -ENOTDIR;
	return ntfs_rename(old_node->vol, old_node->record, old_name,
			   new_node->record, new_name);
}

static const struct inode_ops ntfs_ops = {
	.lookup = ntfs_vfs_lookup,
	.readdir = ntfs_vfs_readdir,
	.read = ntfs_vfs_read,
	.write = ntfs_vfs_write,
	.create = ntfs_vfs_create,
	.mkdir = ntfs_vfs_mkdir,
	.unlink = ntfs_vfs_unlink,
	.rename = ntfs_vfs_rename,
};

static struct inode *ntfs_make_inode(struct ntfs_volume *vol, u64 record,
				     int is_dir, u64 size,
				     struct inode *parent)
{
	struct inode *inode;
	struct ntfs_node *node;

	inode = kzalloc(sizeof(*inode));
	node = kzalloc(sizeof(*node));
	if (!inode || !node) {
		kfree(inode);
		kfree(node);
		return NULL;
	}

	node->vol = vol;
	node->record = record;
	node->is_dir = is_dir;
	node->size = is_dir ? 0 : size;

	inode->ino = 0x20000 + record;
	inode->mode = is_dir ? (S_IFDIR | 0755) : (S_IFREG | 0644);
	inode->uid = 0;
	inode->gid = 0;
	strncpy(inode->label, "unlabeled_t", sizeof(inode->label) - 1);
	inode->size = node->size;
	inode->ops = &ntfs_ops;
	inode->private = node;
	inode->parent = parent;

	return inode;
}

static struct ntfs_mount_info mounts[NTFS_MAX_MOUNTS];
static int mount_count;

static void record_mount(const char *name, const struct partition_info *p)
{
	struct ntfs_mount_info *m;

	if (mount_count >= NTFS_MAX_MOUNTS)
		return;

	m = &mounts[mount_count++];
	memset(m, 0, sizeof(*m));
	strncpy(m->name, name, sizeof(m->name) - 1);
	m->start_lba = p->start_lba;
	m->sectors = p->sectors;
	m->bootable = p->bootable;
}

static int mount_volume(const struct partition_info *p, const char *name)
{
	struct ntfs_volume *vol;
	struct inode *root;
	const char *actual = name;

	vol = ntfs_open(p->start_lba);
	if (!vol)
		return -EIO;

	root = ntfs_make_inode(vol, ntfs_root_record(vol), 1, 0,
			       ramfs_root());
	if (!root) {
		kfree(vol);
		return -ENOMEM;
	}

	if (vfs_mount_dir(name, root) < 0) {
		/* A duplicate name: fall back to a partition-derived one. */
		char alt[16];

		snprintf(alt, sizeof(alt), "ntfs%d", p->index);
		if (vfs_mount_dir(alt, root) < 0) {
			kfree(root->private);
			kfree(root);
			kfree(vol);
			return -EEXIST;
		}
		actual = alt;
	}

	record_mount(actual, p);
	printk("ntfs: mounted at /%s (%llu MiB, %s)\n", actual,
	       (unsigned long long)(p->sectors >> 11),
	       p->bootable ? "boot" : "data");
	return 0;
}

int ntfs_mount_all(void)
{
	int count = part_count();
	char data_name = 'd';
	int i;

	for (i = 0; i < count; i++) {
		const struct partition_info *p = part_get(i);
		char name[8];

		if (!p || p->fs != PART_FS_NTFS)
			continue;

		if (p->bootable) {
			strcpy(name, "c");
		} else {
			name[0] = data_name;
			name[1] = '\0';
			if (data_name < 'z')
				data_name++;
			else
				data_name = 'd';
		}

		mount_volume(p, name);
	}

	return 0;
}

int ntfs_mount_count(void)
{
	return mount_count;
}

const struct ntfs_mount_info *ntfs_mount_get(int index)
{
	if (index < 0 || index >= mount_count)
		return NULL;
	return &mounts[index];
}
