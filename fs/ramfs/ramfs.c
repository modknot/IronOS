/* SPDX-License-Identifier: GPL-2.0 */
#include <kernel/errno.h>
#include <kernel/fs.h>
#include <kernel/mm.h>
#include <kernel/printk.h>
#include <kernel/security.h>
#include <kernel/string.h>
#include <kernel/types.h>

static struct inode root_inode = {
	.ino = 1,
	.mode = S_IFDIR | 0755,
	.uid = 0,
	.gid = 0,
	.label = "unlabeled_t",
	.size = 0,
	.data = NULL,
	.capacity = 0,
	.parent = NULL,
	.children = NULL,
};

static u64 next_ino = 2;

struct inode *ramfs_root(void)
{
	return &root_inode;
}

struct inode *ramfs_lookup(struct inode *dir, const char *name)
{
	struct dentry *entry;

	if (!dir || !S_ISDIR(dir->mode))
		return NULL;

	if (!strcmp(name, "."))
		return dir;

	if (!strcmp(name, ".."))
		return dir->parent ? dir->parent : dir;

	for (entry = dir->children; entry; entry = entry->next) {
		if (!strcmp(entry->name, name))
			return entry->inode;
	}

	return NULL;
}

struct inode *ramfs_create(struct inode *dir, const char *name, u16 mode)
{
	struct dentry *entry;
	struct inode *inode;
	struct security_cred *cred;

	if (!dir || !S_ISDIR(dir->mode) || !name[0] || strlen(name) > NAME_MAX)
		return NULL;

	if (ramfs_lookup(dir, name))
		return NULL;

	entry = kzalloc(sizeof(*entry));
	if (!entry)
		return NULL;

	inode = kzalloc(sizeof(*inode));
	if (!inode) {
		kfree(entry);
		return NULL;
	}

	strncpy(entry->name, name, NAME_MAX);
	entry->name[NAME_MAX] = '\0';
	entry->inode = inode;
	entry->next = dir->children;
	dir->children = entry;

	inode->ino = next_ino++;
	inode->mode = (mode & ~0777) |
		      ((mode & 0777) & ~security_current_umask());
	inode->parent = dir;
	cred = security_current_cred();
	inode->uid = cred ? cred->uid : 0;
	inode->gid = (dir->mode & S_ISGID) ? dir->gid :
		     (cred ? cred->gid : 0);
	if (S_ISDIR(mode) && (dir->mode & S_ISGID))
		inode->mode |= S_ISGID;
	strncpy(inode->label, dir->label[0] ? dir->label : "unlabeled_t",
		sizeof(inode->label) - 1);

	return inode;
}

static void free_inode_tree(struct inode *inode)
{
	struct dentry *entry = inode->children;

	while (entry) {
		struct dentry *next = entry->next;

		free_inode_tree(entry->inode);
		kfree(entry);
		entry = next;
	}

	if (inode->data)
		kfree(inode->data);

	if (inode != &root_inode)
		kfree(inode);
}

struct inode *ramfs_symlink(struct inode *dir, const char *name,
			    const char *target)
{
	struct inode *inode;
	size_t len = strlen(target);

	inode = ramfs_create(dir, name, S_IFLNK | 0777);
	if (!inode)
		return NULL;
	inode->data = kmalloc(len + 1);
	if (!inode->data) {
		(void)ramfs_unlink(dir, name);
		return NULL;
	}
	memcpy(inode->data, target, len + 1);
	inode->size = len;
	inode->capacity = len + 1;
	return inode;
}

int ramfs_unlink(struct inode *dir, const char *name)
{
	struct dentry *entry;
	struct dentry *prev = NULL;

	if (!dir)
		return -EINVAL;
	if (!S_ISDIR(dir->mode))
		return -ENOTDIR;

	for (entry = dir->children; entry; entry = entry->next) {
		if (!strcmp(entry->name, name))
			break;
		prev = entry;
	}

	if (!entry)
		return -ENOENT;

	if (S_ISDIR(entry->inode->mode) && entry->inode->children)
		return -ENOTEMPTY;

	if (prev)
		prev->next = entry->next;
	else
		dir->children = entry->next;

	free_inode_tree(entry->inode);
	kfree(entry);

	return 0;
}

ssize_t ramfs_read(struct inode *inode, void *buf, size_t count, u64 pos)
{
	size_t available;

	if (!inode)
		return -EINVAL;
	if (!S_ISREG(inode->mode))
		return -EISDIR;

	if (pos >= inode->size)
		return 0;

	available = (size_t)(inode->size - pos);
	if (count > available)
		count = available;

	memcpy(buf, inode->data + pos, count);

	return (ssize_t)count;
}

ssize_t ramfs_write(struct inode *inode, const void *buf, size_t count, u64 pos)
{
	u64 needed;
	u8 *new_data;

	if (!inode)
		return -EINVAL;
	if (!S_ISREG(inode->mode))
		return -EISDIR;

	needed = pos + count;
	if (needed > inode->capacity) {
		u64 new_capacity = inode->capacity ? inode->capacity : 64;

		while (new_capacity < needed)
			new_capacity *= 2;

		if (new_capacity > 16 * 1024 * 1024)
			new_capacity = needed;

		new_data = kzalloc((size_t)new_capacity);
		if (!new_data)
			return -ENOMEM;

		if (inode->data && inode->size)
			memcpy(new_data, inode->data, (size_t)inode->size);

		if (inode->data)
			kfree(inode->data);

		inode->data = new_data;
		inode->capacity = new_capacity;
	}

	memcpy(inode->data + pos, buf, count);

	if (needed > inode->size)
		inode->size = needed;

	return (ssize_t)count;
}

int ramfs_truncate(struct inode *inode, u64 size)
{
	u8 *new_data;

	if (!inode)
		return -EINVAL;
	if (!S_ISREG(inode->mode))
		return -EISDIR;

	if (size == 0) {
		if (inode->data)
			kfree(inode->data);
		inode->data = NULL;
		inode->capacity = 0;
		inode->size = 0;
		return 0;
	}

	if (size > inode->capacity) {
		new_data = kzalloc((size_t)size);
		if (!new_data)
			return -ENOMEM;

		if (inode->data)
			memcpy(new_data, inode->data, (size_t)inode->size);

		if (inode->data)
			kfree(inode->data);

		inode->data = new_data;
		inode->capacity = size;
	}

	inode->size = size;

	return 0;
}

int ramfs_readdir(struct inode *dir, int (*cb)(const char *name, void *arg), void *arg)
{
	struct dentry *entry;
	int ret;

	if (!dir)
		return -EINVAL;
	if (!S_ISDIR(dir->mode))
		return -ENOTDIR;

	for (entry = dir->children; entry; entry = entry->next) {
		ret = cb(entry->name, arg);
		if (ret)
			return ret;
	}

	return 0;
}
