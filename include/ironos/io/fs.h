/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_IO_FS_H
#define _IRONOS_IO_FS_H

#ifdef __cplusplus
extern "C" {
#endif

#include <ironos/io/types.h>

#define IO_NAME_MAX 255
#define IO_PATH_MAX 1024
#define IO_NODE_LABEL_MAX 64
#define IO_NODE_TYPE_MASK 0170000
#define IO_NODE_FILE      0100000
#define IO_NODE_DIR       0040000
#define IO_NODE_SUID      04000
#define IO_NODE_SGID      02000
#define IO_NODE_STICKY    01000

#define IO_FS_EXT2 1
#define IO_FS_FAT32 2
#define IO_FS_NTFS 3
#define IO_FS_RAMFS 4
#define IO_IS_FILE(m) (((m) & IO_NODE_TYPE_MASK) == IO_NODE_FILE)
#define IO_IS_DIR(m) (((m) & IO_NODE_TYPE_MASK) == IO_NODE_DIR)

#define IO_OPEN_READ   1
#define IO_OPEN_WRITE  2
#define IO_OPEN_CREATE 4
#define IO_OPEN_TRUNC  8

#define IO_SEEK_SET 0
#define IO_SEEK_CUR 1
#define IO_SEEK_END 2

struct io_stat {
	u64 size;
	u32 mode;
	u32 uid;
	u32 gid;
	u32 reserved;
	u64 ino;
	char label[64];
};

struct io_statfs {
	u64 block_size;
	u64 total_blocks;
	u64 free_blocks;
	u32 fs_type;
	u32 reserved;
};

struct io_dentry;

struct io_node {
	u64 ino;
	u16 mode;
	u32 uid;
	u32 gid;
	u64 size;
	u64 capacity;
	struct io_node *parent;
	struct io_dentry *children;
	const void *ops;
	void *private;
	char label[IO_NODE_LABEL_MAX];
	char path[IO_PATH_MAX];
};

struct io_dentry {
	char name[IO_NAME_MAX + 1];
	struct io_node *inode;
	struct io_dentry *next;
};

struct io_node *io_fs_root(void);
struct io_node *io_fs_root_lookup(struct io_node *dir, const char *name);
struct io_node *io_fs_root_create(struct io_node *dir, const char *name,
				  u16 mode);
struct io_node *io_fs_lookup(const char *path, struct io_node *cwd);
struct io_node *io_fs_child(struct io_node *dir, const char *name);
int io_fs_readdir(struct io_node *dir,
		  int (*cb)(const char *name, void *arg), void *arg);
int io_fs_mkdir(struct io_node *cwd, const char *path);
struct io_node *io_fs_create_file(struct io_node *cwd, const char *path);
int io_fs_unlink(struct io_node *cwd, const char *path);
int io_fs_rmdir(struct io_node *cwd, const char *path);
int io_fs_rename(struct io_node *cwd, const char *oldpath,
		 const char *newpath);
ssize_t io_fs_read_at(struct io_node *inode, void *buf, size_t count,
		      u64 pos);
ssize_t io_fs_write_at(struct io_node *inode, const void *buf, size_t count,
		       u64 pos);
int io_fs_truncate(struct io_node *inode, u64 size);
int io_fs_chmod(struct io_node *inode, u16 mode);
int io_fs_chown(struct io_node *inode, u32 uid, u32 gid);
int io_fs_set_label(struct io_node *inode, const char *label);
const char *io_fs_basename(const char *path);

long io_file_open(const char *path, unsigned int flags);
long io_file_read(long handle, void *buffer, size_t length);
long io_file_write(long handle, const void *buffer, size_t length);
long io_file_close(long handle);
long io_file_seek(long handle, long offset, int whence);
int io_fsync(long handle);
int io_sync(void);
int io_flock(long handle, int op);
#define IO_LOCK_SH 1
#define IO_LOCK_EX 2
#define IO_LOCK_NB 4
#define IO_LOCK_UN 8
int io_fs_statfs(const char *path, struct io_statfs *out);
int io_stat(const char *path, struct io_stat *out);
long io_readdir(const char *path, unsigned long index, char *name,
		size_t size);
int io_mkdir(const char *path);
int io_unlink(const char *path);
int io_rmdir(const char *path);
int io_rename(const char *oldpath, const char *newpath);
int io_chdir(const char *path);
long io_getcwd(char *buf, size_t size);
long io_chmod(const char *path, u32 mode);
long io_chown(const char *path, u32 uid, u32 gid);
long io_setlabel(const char *path, const char *label);
int io_umask(unsigned int mask);

#ifdef __cplusplus
}
#endif

#endif /* _IRONOS_IO_FS_H */
