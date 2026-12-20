/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_FS_H
#define _IRONOS_FS_H
#include <kernel/types.h>
#define NAME_MAX 255
#define PATH_MAX 1024
#define S_IFMT   0170000
#define S_IFREG  0100000
#define S_IFDIR  0040000
#define S_ISUID  04000
#define S_ISGID  02000
#define S_ISVTX  01000
#define S_ISREG(m) (((m) & S_IFMT) == S_IFREG)
#define S_ISDIR(m) (((m) & S_IFMT) == S_IFDIR)
#define INODE_LABEL_MAX 64
struct dentry;
struct inode {
	u64 ino;
	u16 mode;
	u32 uid;
	u32 gid;
	u64 size;
	u64 capacity;
	struct inode *parent;
	struct dentry *children;
	const void *ops;
	void *private;
	char label[INODE_LABEL_MAX];
	char path[PATH_MAX];
};
struct dentry {
	char name[NAME_MAX + 1];
	struct inode *inode;
	struct dentry *next;
};
struct inode *ramfs_root(void);
struct inode *ramfs_lookup(struct inode *dir, const char *name);
struct inode *ramfs_create(struct inode *dir, const char *name, u16 mode);
struct inode *vfs_lookup_path(const char *path, struct inode *cwd);
struct inode *vfs_lookup_child(struct inode *dir, const char *name);
int vfs_readdir(struct inode *dir, int (*cb)(const char *name, void *arg),
		void *arg);
int vfs_mkdir(struct inode *cwd, const char *path);
struct inode *vfs_create_file(struct inode *cwd, const char *path);
int vfs_unlink(struct inode *cwd, const char *path);
int vfs_rmdir(struct inode *cwd, const char *path);
int vfs_rename(struct inode *cwd, const char *oldpath, const char *newpath);
ssize_t vfs_read(struct inode *inode, void *buf, size_t count, u64 pos);
ssize_t vfs_write(struct inode *inode, const void *buf, size_t count, u64 pos);
int vfs_truncate(struct inode *inode, u64 size);
int vfs_chmod(struct inode *inode, u16 mode);
int vfs_chown(struct inode *inode, u32 uid, u32 gid);
int vfs_set_label(struct inode *inode, const char *label);
const char *vfs_basename(const char *path);
#endif
