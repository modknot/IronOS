/* SPDX-License-Identifier: GPL-2.0 */
#include <kernel/block.h>
#include <kernel/errno.h>
#include <kernel/fs.h>
#include <kernel/mm.h>
#include <kernel/security.h>
#include <kernel/spinlock.h>
#include <kernel/string.h>
#include <kernel/types.h>


#define PAGE_CACHE_PAGES 256U

struct page_cache_entry {
	const struct inode_ops *ops;
	u64 ino;
	u64 index;
	u32 length;
	u8 valid;
	u8 data[4096];
};

static struct page_cache_entry *page_cache;
static spinlock_t page_cache_lock = SPINLOCK_INIT;

static int page_cache_slot(const struct inode *inode, u64 index)
{
	u64 hash = (u64)(uintptr_t)inode->ops + inode->ino;

	hash ^= index * 0x9e3779b97f4a7c15ULL;
	hash ^= hash >> 32;
	return (int)(hash % PAGE_CACHE_PAGES);
}

static void page_cache_invalidate(struct inode *inode)
{
	u32 i;

	if (!page_cache || !inode || !inode->ops)
		return;
	spin_lock(&page_cache_lock);
	for (i = 0; i < PAGE_CACHE_PAGES; i++) {
		struct page_cache_entry *entry = &page_cache[i];

		if (entry->valid && entry->ops == inode->ops &&
		    entry->ino == inode->ino)
			entry->valid = 0;
	}
	spin_unlock(&page_cache_lock);
}

static ssize_t vfs_read_cached(struct inode *inode, void *buf, size_t count,
			       u64 pos)
{
	u8 *page;
	u8 *out = buf;
	size_t done = 0;

	if (!count)
		return 0;
	if (!page_cache) {
		spin_lock(&page_cache_lock);
		if (!page_cache)
			page_cache = kzalloc(sizeof(*page_cache) * PAGE_CACHE_PAGES);
		spin_unlock(&page_cache_lock);
		if (!page_cache)
			return inode->ops->read(inode, buf, count, pos);
	}
	page = kmalloc(4096);
	if (!page)
		return inode->ops->read(inode, buf, count, pos);

	while (done < count) {
		u64 index = pos >> 12;
		u32 offset = (u32)(pos & 4095);
		size_t chunk = 4096 - offset;
		struct page_cache_entry *entry;
		int slot;
		ssize_t got;

		if (chunk > count - done)
			chunk = count - done;
		slot = page_cache_slot(inode, index);
		entry = &page_cache[slot];
		spin_lock(&page_cache_lock);
		if (entry->valid && entry->ops == inode->ops &&
		    entry->ino == inode->ino && entry->index == index) {
			if (offset >= entry->length) {
				spin_unlock(&page_cache_lock);
				break;
			}
			if (chunk > entry->length - offset)
				chunk = entry->length - offset;
			memcpy(out + done, entry->data + offset, chunk);
			spin_unlock(&page_cache_lock);
			done += chunk;
			pos += chunk;
			continue;
		}
		spin_unlock(&page_cache_lock);
		got = inode->ops->read(inode, page, 4096, index << 12);
		if (got < 0) {
			kfree(page);
			return done ? (ssize_t)done : got;
		}
		spin_lock(&page_cache_lock);
		if (page_cache[slot].valid && page_cache[slot].ops == inode->ops &&
		    page_cache[slot].ino == inode->ino &&
		    page_cache[slot].index == index) {
			/* Another CPU filled the same slot; keep its copy. */
		} else {
			entry->ops = inode->ops;
			entry->ino = inode->ino;
			entry->index = index;
			entry->length = (u32)got;
			memcpy(entry->data, page, 4096);
			entry->valid = 1;
		}
		spin_unlock(&page_cache_lock);
		if (!got || offset >= (u32)got)
			break;
		if (chunk > (size_t)got - offset)
			chunk = (size_t)got - offset;
		memcpy(out + done, page + offset, chunk);
		done += chunk;
		pos += chunk;
	}
	kfree(page);
	return (ssize_t)done;
}

static struct inode *dir_lookup(struct inode *dir, const char *name)
{
	if (!dir)
		return NULL;

	if (!strcmp(name, "."))
		return dir;

	if (!strcmp(name, ".."))
		return dir->parent ? dir->parent : dir;

	if (dir->ops && dir->ops->lookup)
		return dir->ops->lookup(dir, name);

	return ramfs_lookup(dir, name);
}

struct inode *vfs_lookup_child(struct inode *dir, const char *name)
{
	if (security_inode_permission(dir, MAY_EXEC) < 0)
		return NULL;
	return dir_lookup(dir, name);
}

int vfs_fsync(struct inode *inode)
{
	(void)inode;
	return block_flush() < 0 ? -EIO : 0;
}

int vfs_statfs_path(const char *path, struct vfs_statfs *out)
{
	struct inode *inode;
	int ret;

	if (!path || !out)
		return -EINVAL;
	inode = vfs_lookup_path(path, ramfs_root());
	if (!inode)
		return -ENOENT;
	memset(out, 0, sizeof(*out));
	if (inode->ops && inode->ops->statfs) {
		ret = inode->ops->statfs(inode, out);
		return ret < 0 ? ret : 0;
	}
	out->fs_type = VFS_FS_RAMFS;
	out->block_size = 4096;
	return 0;
}

const char *vfs_basename(const char *path)
{
	const char *base = path;

	while (*path) {
		if (*path == '/')
			base = path + 1;
		path++;
	}

	return base;
}

static int split_path(const char *path, char *component, size_t size, const char **rest)
{
	size_t len = 0;

	while (*path == '/')
		path++;

	if (!*path)
		return 0;

	while (*path && *path != '/') {
		if (len + 1 >= size)
			return -ENAMETOOLONG;
		component[len++] = *path++;
	}

	component[len] = '\0';

	while (*path == '/')
		path++;

	*rest = path;

	return 1;
}

static struct inode *lookup_path_internal(const char *path, struct inode *cwd,
					  int follow_final)
{
	struct inode *current = cwd ? cwd : ramfs_root();
	char work[PATH_MAX];
	char target[PATH_MAX];
	char combined[PATH_MAX];
	const char *rest;
	int links = 0;

	if (!path || strlen(path) >= PATH_MAX)
		return NULL;
	strcpy(work, path);
	rest = work;
	if (path[0] == '/')
		current = ramfs_root();

	for (;;) {
		char component[NAME_MAX + 1];
		struct inode *next;
		int ret = split_path(rest, component, sizeof(component), &rest);

		if (ret < 0)
			return NULL;
		if (ret == 0)
			break;
		if (!S_ISDIR(current->mode))
			return NULL;
		if (security_inode_permission(current, MAY_EXEC) < 0)
			return NULL;
		next = dir_lookup(current, component);
		if (!next)
			return NULL;
		if (S_ISLNK(next->mode) && (*rest != '\0' || follow_final)) {
			ssize_t n;
			size_t tl;
			size_t rl = strlen(rest);

			if (++links > 8)
				return NULL;
			n = vfs_readlink(next, target, sizeof(target) - 1);
			if (n <= 0)
				return NULL;
			target[n] = '\0';
			tl = (size_t)n;
			if (tl + 1 + rl + 1 > sizeof(combined))
				return NULL;
			memcpy(combined, target, tl);
			if (rl) {
				combined[tl++] = '/';
				memcpy(combined + tl, rest, rl);
				tl += rl;
			}
			combined[tl] = '\0';
			strcpy(work, combined);
			rest = work;
			if (target[0] == '/')
				current = ramfs_root();
			continue;
		}
		current = next;
	}
	return current;
}

struct inode *vfs_lookup_path(const char *path, struct inode *cwd)
{
	return lookup_path_internal(path, cwd, 1);
}

struct inode *vfs_lookup_path_nofollow(const char *path, struct inode *cwd)
{
	return lookup_path_internal(path, cwd, 0);
}

static int split_parent(const char *path, char *parent_path, char *name)
{
	const char *slash = strrchr(path, '/');
	const char *base;

	if (!slash) {
		parent_path[0] = '\0';
		strncpy(name, path, NAME_MAX);
		name[NAME_MAX] = '\0';
		return 0;
	}

	if (slash == path) {
		parent_path[0] = '/';
		parent_path[1] = '\0';
	} else {
		size_t len = (size_t)(slash - path);

		if (len >= PATH_MAX)
			return -ENAMETOOLONG;
		memcpy(parent_path, path, len);
		parent_path[len] = '\0';
	}

	base = slash + 1;
	if (strlen(base) > NAME_MAX)
		return -ENAMETOOLONG;

	strcpy(name, base);

	return 0;
}

int vfs_mkdir(struct inode *cwd, const char *path)
{
	char parent_path[PATH_MAX];
	char name[NAME_MAX + 1];
	struct inode *parent;
	int ret;

	ret = split_parent(path, parent_path, name);
	if (ret < 0)
		return ret;

	parent = vfs_lookup_path(parent_path, cwd);
	if (!parent)
		return -ENOENT;
	if (!S_ISDIR(parent->mode))
		return -ENOTDIR;
	ret = security_inode_permission(parent, MAY_WRITE | MAY_EXEC);
	if (ret < 0)
		return ret;

	/* Mounted filesystems implement mkdir themselves. */
	if (dir_lookup(parent, name))
		return -EEXIST;
	if (parent->ops) {
		if (!parent->ops->mkdir)
			return -ENOSYS;
		return parent->ops->mkdir(parent, name) ? 0 : -ENOMEM;
	}

	if (!ramfs_create(parent, name, S_IFDIR | 0755))
		return -ENOMEM;

	return 0;
}

int vfs_symlink(struct inode *cwd, const char *path, const char *target)
{
	char parent_path[PATH_MAX];
	char name[NAME_MAX + 1];
	struct inode *parent;
	int ret;

	if (!target || !target[0] || strlen(target) >= PATH_MAX)
		return -EINVAL;
	ret = split_parent(path, parent_path, name);
	if (ret < 0)
		return ret;
	if (!name[0] || !strcmp(name, ".") || !strcmp(name, ".."))
		return -EINVAL;
	parent = vfs_lookup_path(parent_path, cwd);
	if (!parent)
		return -ENOENT;
	if (!S_ISDIR(parent->mode))
		return -ENOTDIR;
	ret = security_inode_permission(parent, MAY_WRITE | MAY_EXEC);
	if (ret < 0)
		return ret;
	if (dir_lookup(parent, name))
		return -EEXIST;
	if (parent->ops) {
		if (!parent->ops->symlink)
			return -EOPNOTSUPP;
		return parent->ops->symlink(parent, name, target) ? 0 : -ENOMEM;
	}
	return ramfs_symlink(parent, name, target) ? 0 : -ENOMEM;
}

struct inode *vfs_create_file(struct inode *cwd, const char *path)
{
	char parent_path[PATH_MAX];
	char name[NAME_MAX + 1];
	struct inode *parent;

	if (split_parent(path, parent_path, name) < 0)
		return NULL;

	parent = vfs_lookup_path(parent_path, cwd);
	if (!parent || !S_ISDIR(parent->mode))
		return NULL;
	if (security_inode_permission(parent, MAY_WRITE | MAY_EXEC) < 0)
		return NULL;

	if (parent->ops) {
		struct inode *created;

		if (!parent->ops->create)
			return NULL;
		created = parent->ops->create(parent, name);
		if (created)
			page_cache_invalidate(created);
		return created;
	}

	return ramfs_create(parent, name, S_IFREG | 0644);
}

static int sticky_denied(struct inode *parent, struct inode *target)
{
	struct security_cred *cred;

	if (!(parent->mode & S_ISVTX))
		return 0;
	cred = security_current_cred();
	if (!cred)
		return 1;
	if (security_has_cap(CAP_FOWNER))
		return 0;
	return cred->uid != parent->uid && cred->uid != target->uid;
}

static int vfs_remove(struct inode *cwd, const char *path, int want_dir)
{
	char parent_path[PATH_MAX];
	char name[NAME_MAX + 1];
	struct inode *parent;
	struct inode *target;
	int ret;

	ret = split_parent(path, parent_path, name);
	if (ret < 0)
		return ret;
	if (!name[0] || !strcmp(name, ".") || !strcmp(name, ".."))
		return -EINVAL;

	parent = vfs_lookup_path(parent_path, cwd);
	if (!parent)
		return -ENOENT;
	if (!S_ISDIR(parent->mode))
		return -ENOTDIR;
	ret = security_inode_permission(parent, MAY_WRITE | MAY_EXEC);
	if (ret < 0)
		return ret;

	if (parent->ops) {
		if (!parent->ops->unlink)
			return -ENOSYS;
		target = dir_lookup(parent, name);
	} else {
		target = ramfs_lookup(parent, name);
	}
	if (!target)
		return -ENOENT;
	if (want_dir ? !S_ISDIR(target->mode) : S_ISDIR(target->mode))
		return want_dir ? -ENOTDIR : -EISDIR;
	if (sticky_denied(parent, target))
		return -EPERM;

	if (parent->ops) {
		page_cache_invalidate(target);
		return parent->ops->unlink(parent, name);
	}
	return ramfs_unlink(parent, name);
}

int vfs_unlink(struct inode *cwd, const char *path)
{
	return vfs_remove(cwd, path, 0);
}

int vfs_rmdir(struct inode *cwd, const char *path)
{
	return vfs_remove(cwd, path, 1);
}

static int same_inode(struct inode *a, struct inode *b)
{
	if (a == b)
		return 1;
	if (!a || !b || !a->ops || a->ops != b->ops)
		return 0;
	return a->ino == b->ino;
}

int vfs_rename(struct inode *cwd, const char *oldpath, const char *newpath)
{
	char old_parent_path[PATH_MAX];
	char new_parent_path[PATH_MAX];
	char old_name[NAME_MAX + 1];
	char new_name[NAME_MAX + 1];
	struct inode *old_parent;
	struct inode *new_parent;
	struct inode *target;
	struct inode *existing;
	struct inode *walk;
	struct dentry *entry;
	struct dentry *prev = NULL;
	int ret;

	ret = split_parent(oldpath, old_parent_path, old_name);
	if (ret < 0)
		return ret;
	ret = split_parent(newpath, new_parent_path, new_name);
	if (ret < 0)
		return ret;
	if (!old_name[0] || !new_name[0] ||
	    !strcmp(old_name, ".") || !strcmp(old_name, "..") ||
	    !strcmp(new_name, ".") || !strcmp(new_name, ".."))
		return -EINVAL;

	old_parent = vfs_lookup_path(old_parent_path, cwd);
	if (!old_parent)
		return -ENOENT;
	new_parent = vfs_lookup_path(new_parent_path, cwd);
	if (!new_parent)
		return -ENOENT;
	if (!S_ISDIR(old_parent->mode) || !S_ISDIR(new_parent->mode))
		return -ENOTDIR;
	ret = security_inode_permission(old_parent, MAY_WRITE | MAY_EXEC);
	if (ret < 0)
		return ret;
	ret = security_inode_permission(new_parent, MAY_WRITE | MAY_EXEC);
	if (ret < 0)
		return ret;

	target = dir_lookup(old_parent, old_name);
	if (!target)
		return -ENOENT;
	if (sticky_denied(old_parent, target))
		return -EPERM;
	existing = dir_lookup(new_parent, new_name);
	if (existing)
		return -EEXIST;
	if (S_ISDIR(target->mode)) {
		for (walk = new_parent; walk; walk = walk->parent) {
			if (same_inode(walk, target))
				return -EINVAL;
		}
	}

	if (old_parent->ops != new_parent->ops)
		return -EXDEV;
	if (old_parent->ops) {
		if (!old_parent->ops->rename)
			return -ENOSYS;
		return old_parent->ops->rename(old_parent, old_name,
					       new_parent, new_name);
	}

	for (entry = old_parent->children; entry; entry = entry->next) {
		if (!strcmp(entry->name, old_name))
			break;
		prev = entry;
	}
	if (!entry)
		return -ENOENT;

	if (prev)
		prev->next = entry->next;
	else
		old_parent->children = entry->next;

	strcpy(entry->name, new_name);
	entry->next = new_parent->children;
	new_parent->children = entry;
	target->parent = new_parent;
	return 0;
}

int vfs_readdir(struct inode *dir, int (*cb)(const char *name, void *arg),
		void *arg)
{
	if (!dir)
		return -EINVAL;
	if (!S_ISDIR(dir->mode))
		return -ENOTDIR;
	if (security_inode_permission(dir, MAY_READ | MAY_EXEC) < 0)
		return -EACCES;

	if (dir->ops && dir->ops->readdir)
		return dir->ops->readdir(dir, cb, arg);

	return ramfs_readdir(dir, cb, arg);
}

int vfs_mount_dir(const char *name, struct inode *dir)
{
	struct inode *root = ramfs_root();
	struct dentry *entry;

	if (!root || !dir || !name || !name[0])
		return -EINVAL;
	if (!S_ISDIR(dir->mode))
		return -ENOTDIR;
	for (entry = root->children; entry; entry = entry->next) {
		if (!strcmp(entry->name, name)) {
			entry->inode = dir;
			return 0;
		}
	}

	entry = kzalloc(sizeof(*entry));
	if (!entry)
		return -ENOMEM;

	strncpy(entry->name, name, NAME_MAX);
	entry->name[NAME_MAX] = '\0';
	entry->inode = dir;
	entry->next = root->children;
	root->children = entry;

	return 0;
}

ssize_t vfs_readlink(struct inode *inode, char *buf, size_t size)
{
	if (!inode || !buf)
		return -EINVAL;
	if (!inode->ops) {
		size_t n;

		if (!S_ISLNK(inode->mode) || !inode->data)
			return -EINVAL;
		n = inode->size < size ? (size_t)inode->size : size;
		memcpy(buf, inode->data, n);
		return (ssize_t)n;
	}
	if (!inode->ops->readlink)
		return -EINVAL;
	return inode->ops->readlink(inode, buf, size);
}

ssize_t vfs_read(struct inode *inode, void *buf, size_t count, u64 pos)
{
	if (!inode)
		return -EINVAL;
	if (security_inode_permission(inode, MAY_READ) < 0)
		return -EACCES;

	if (inode->ops && inode->ops->read) {
		if (inode->ops->nocache)
			return inode->ops->read(inode, buf, count, pos);
		return vfs_read_cached(inode, buf, count, pos);
	}

	return ramfs_read(inode, buf, count, pos);
}

ssize_t vfs_write(struct inode *inode, const void *buf, size_t count, u64 pos)
{
	if (!inode)
		return -EINVAL;
	if (security_inode_permission(inode, MAY_WRITE) < 0)
		return -EACCES;

	if (inode->ops) {
		ssize_t ret;

		if (!inode->ops->write)
			return -ENOSYS;
		page_cache_invalidate(inode);
		ret = inode->ops->write(inode, buf, count, pos);
		page_cache_invalidate(inode);
		return ret;
	}

	return ramfs_write(inode, buf, count, pos);
}

int vfs_truncate(struct inode *inode, u64 size)
{
	if (!inode)
		return -EINVAL;
	if (security_inode_permission(inode, MAY_WRITE) < 0)
		return -EACCES;

	if (inode->ops) {
		int ret;

		if (!inode->ops->truncate)
			return -ENOSYS;
		page_cache_invalidate(inode);
		ret = inode->ops->truncate(inode, size);
		page_cache_invalidate(inode);
		return ret;
	}

	return ramfs_truncate(inode, size);
}

int vfs_chmod(struct inode *inode, u16 mode)
{
	struct security_cred *cred = security_current_cred();
	u16 new_mode;

	if (!inode || !cred || (mode & ~07777))
		return -EINVAL;
	if (cred->uid != inode->uid && !security_has_cap(CAP_FOWNER))
		return -EPERM;
	if (security_mac_permission(inode, MAY_WRITE) < 0)
		return -EACCES;
	new_mode = (inode->mode & S_IFMT) | mode;
	if (inode->ops) {
		if (!inode->ops->setattr)
			return -EROFS;
		return inode->ops->setattr(inode, new_mode, inode->uid,
					   inode->gid);
	}
	inode->mode = new_mode;
	return 0;
}

int vfs_chown(struct inode *inode, u32 uid, u32 gid)
{
	if (!inode)
		return -EINVAL;
	if (!security_has_cap(CAP_CHOWN))
		return -EPERM;
	if (security_mac_permission(inode, MAY_WRITE) < 0)
		return -EACCES;
	if (inode->ops) {
		if (!inode->ops->setattr)
			return -EROFS;
		return inode->ops->setattr(inode, inode->mode, uid, gid);
	}
	inode->uid = uid;
	inode->gid = gid;
	inode->mode &= ~(S_ISUID | S_ISGID);
	return 0;
}

int vfs_set_label(struct inode *inode, const char *label)
{
	size_t i;
	size_t len;

	if (!inode || !label)
		return -EINVAL;
	if (!security_has_cap(CAP_MAC_ADMIN))
		return -EPERM;
	len = strlen(label);
	if (!len || len >= INODE_LABEL_MAX)
		return -EINVAL;
	for (i = 0; i < len; i++) {
		char c = label[i];

		if (!((c >= 'a' && c <= 'z') ||
		      (c >= 'A' && c <= 'Z') ||
		      (c >= '0' && c <= '9') ||
		      c == '_' || c == '-' || c == '.'))
			return -EINVAL;
	}
	if (inode->ops) {
		if (!inode->ops->set_label)
			return -EROFS;
		return inode->ops->set_label(inode, label);
	}
	strncpy(inode->label, label, sizeof(inode->label) - 1);
	inode->label[sizeof(inode->label) - 1] = '\0';
	return 0;
}

const char *strerror(int err)
{
	switch (-err) {
	case EPERM:
		return "operation not permitted";
	case ENOENT:
		return "no such file or directory";
	case ESRCH:
		return "no such process";
	case EINTR:
		return "interrupted system call";
	case EXDEV:
		return "cross-device rename";
	case ESPIPE:
		return "illegal seek on pipe";
	case EPIPE:
		return "broken pipe";
	case EIO:
		return "i/o error";
	case EBADF:
		return "bad file descriptor";
	case ENOMEM:
		return "out of memory";
	case EACCES:
		return "permission denied";
	case EFAULT:
		return "bad address";
	case EBUSY:
		return "device busy";
	case EEXIST:
		return "already exists";
	case ENODEV:
		return "no such device";
	case ENOTDIR:
		return "not a directory";
	case EISDIR:
		return "is a directory";
	case EINVAL:
		return "invalid argument";
	case EFBIG:
		return "file too large";
	case ENOSPC:
		return "no space left on device";
	case EROFS:
		return "read-only filesystem";
	case ENAMETOOLONG:
		return "name too long";
	case ENOSYS:
		return "not supported";
	case ENOTSUP:
		return "not supported";
	case ENOTEMPTY:
		return "directory not empty";
	default:
		return "unknown error";
	}
}
