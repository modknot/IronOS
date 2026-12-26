/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_FS_H
#define _IRONOS_FS_H

#include <kernel/types.h>

#define NAME_MAX 255
#define PATH_MAX 1024

#define S_IFMT   0170000
#define S_IFREG  0100000
#define S_IFDIR  0040000
#define S_IFLNK  0120000
#define S_ISUID  04000
#define S_ISGID  02000
#define S_ISVTX  01000

#define S_ISREG(m) (((m) & S_IFMT) == S_IFREG)
#define S_ISDIR(m) (((m) & S_IFMT) == S_IFDIR)
#define S_ISLNK(m) (((m) & S_IFMT) == S_IFLNK)

struct inode;

#define INODE_LABEL_MAX 64

#define VFS_FS_EXT2 1
#define VFS_FS_FAT32 2
#define VFS_FS_NTFS 3
#define VFS_FS_RAMFS 4
#define VFS_FS_EXFAT 5

struct vfs_statfs {
	u64 block_size;
	u64 total_blocks;
	u64 free_blocks;
	u32 fs_type;
	u32 reserved;
};

/*
 * Per-filesystem operations.  An inode with a NULL ops table belongs to
 * ramfs and is handled by the ramfs helpers; mounted filesystems such as
 * FAT32 supply their own lookup/read/readdir.
 */
struct inode_ops {
	struct inode *(*lookup)(struct inode *dir, const char *name);
	int (*readdir)(struct inode *dir,
		       int (*cb)(const char *name, void *arg), void *arg);
	ssize_t (*read)(struct inode *inode, void *buf, size_t count, u64 pos);
	ssize_t (*write)(struct inode *inode, const void *buf, size_t count,
			 u64 pos);
	int (*truncate)(struct inode *inode, u64 size);
	struct inode *(*create)(struct inode *dir, const char *name);
	struct inode *(*mkdir)(struct inode *dir, const char *name);
	int (*unlink)(struct inode *dir, const char *name);
	int (*rename)(struct inode *old_dir, const char *old_name,
		      struct inode *new_dir, const char *new_name);
	int (*setattr)(struct inode *inode, u16 mode, u32 uid, u32 gid);
	int (*set_label)(struct inode *inode, const char *label);
	int (*statfs)(struct inode *inode, struct vfs_statfs *out);
	int nocache;	/* generated files: bypass the page cache */
	ssize_t (*readlink)(struct inode *inode, char *buf, size_t size);
	struct inode *(*symlink)(struct inode *dir, const char *name,
				 const char *target);
};

struct inode {
	u64 ino;
	u16 mode;
	u32 uid;
	u32 gid;
	u64 size;
	u8 *data;
	u64 capacity;
	struct inode *parent;
	struct dentry *children;
	const struct inode_ops *ops;	/* NULL means ramfs */
	void *private;			/* filesystem specific data */
	char label[INODE_LABEL_MAX];
};

struct dentry {
	char name[NAME_MAX + 1];
	struct inode *inode;
	struct dentry *next;
};

struct inode *ramfs_root(void);
struct inode *ramfs_lookup(struct inode *dir, const char *name);
struct inode *ramfs_create(struct inode *dir, const char *name, u16 mode);
int ramfs_unlink(struct inode *dir, const char *name);
ssize_t ramfs_read(struct inode *inode, void *buf, size_t count, u64 pos);
ssize_t ramfs_write(struct inode *inode, const void *buf, size_t count, u64 pos);
int ramfs_truncate(struct inode *inode, u64 size);
int ramfs_readdir(struct inode *dir, int (*cb)(const char *name, void *arg), void *arg);
struct inode *ramfs_symlink(struct inode *dir, const char *name, const char *target);

struct inode *vfs_lookup_path(const char *path, struct inode *cwd);
struct inode *vfs_lookup_path_nofollow(const char *path, struct inode *cwd);
struct inode *vfs_lookup_child(struct inode *dir, const char *name);
int vfs_readdir(struct inode *dir, int (*cb)(const char *name, void *arg),
		void *arg);
int vfs_mount_dir(const char *name, struct inode *dir);
int vfs_mkdir(struct inode *cwd, const char *path);
int vfs_symlink(struct inode *cwd, const char *path, const char *target);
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
int vfs_fsync(struct inode *inode);
int vfs_statfs_path(const char *path, struct vfs_statfs *out);
ssize_t vfs_readlink(struct inode *inode, char *buf, size_t size);

const char *vfs_basename(const char *path);

#endif /* _IRONOS_FS_H */
