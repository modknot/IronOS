/* SPDX-License-Identifier: GPL-2.0 */
#include <ironos/io/io.h>

extern void *malloc(size_t size);
extern void *calloc(size_t count, size_t size);
extern void *realloc(void *ptr, size_t size);
extern void free(void *ptr);

struct host_inode;
struct host_inode_ops;

struct host_inode {
	u64 ino;
	u16 mode;
	u32 uid;
	u32 gid;
	u64 size;
	u8 *data;
	u64 capacity;
	struct host_inode *parent;
	void *children;
	const struct host_inode_ops *ops;
	void *private;
	char label[64];
};

extern struct host_inode *ramfs_root(void);
extern struct host_inode *vfs_lookup_path(const char *path,
					  struct host_inode *cwd);
extern struct host_inode *vfs_create_file(struct host_inode *cwd,
					  const char *path);
extern int vfs_mkdir(struct host_inode *cwd, const char *path);
extern ssize_t vfs_read(struct host_inode *inode, void *buf, size_t count,
			u64 pos);
extern ssize_t vfs_write(struct host_inode *inode, const void *buf,
			 size_t count, u64 pos);
extern int vfs_truncate(struct host_inode *inode, u64 size);

struct io_node *io_fs_root(void)
{
	return (struct io_node *)ramfs_root();
}

struct io_node *io_fs_lookup(const char *path, struct io_node *cwd)
{
	return (struct io_node *)vfs_lookup_path(path,
						 (struct host_inode *)cwd);
}

struct io_node *io_fs_create_file(struct io_node *cwd, const char *path)
{
	return (struct io_node *)vfs_create_file((struct host_inode *)cwd,
						 path);
}

int io_fs_mkdir(struct io_node *cwd, const char *path)
{
	return vfs_mkdir((struct host_inode *)cwd, path);
}

ssize_t io_fs_read_at(struct io_node *inode, void *buf, size_t count,
		      u64 pos)
{
	return vfs_read((struct host_inode *)inode, buf, count, pos);
}

ssize_t io_fs_write_at(struct io_node *inode, const void *buf, size_t count,
		       u64 pos)
{
	return vfs_write((struct host_inode *)inode, buf, count, pos);
}

int io_fs_truncate(struct io_node *inode, u64 size)
{
	return vfs_truncate((struct host_inode *)inode, size);
}

void *io_mem_alloc(size_t size)
{
	return malloc(size);
}

void *io_mem_zalloc(size_t size)
{
	return calloc(1, size);
}

void *io_mem_realloc(void *ptr, size_t size)
{
	return realloc(ptr, size);
}

void io_mem_free(const void *ptr)
{
	free((void *)ptr);
}
