/* SPDX-License-Identifier: GPL-2.0 */
#include <ironos/native.h>
#include <ironos/io/io.h>
#include "io_internal.h"

/* ---- VFS shim over file syscalls ---- */
#define IO_FS_NODES 512
static struct io_node io_fs_nodes[IO_FS_NODES];
static struct io_dentry io_fs_dentries[IO_FS_NODES * 4];
static int io_fs_node_count;
static int io_fs_dentry_count;
static int io_fs_root_ready;

static int strncasecmp_local(const char *a, const char *b, size_t n)
{
	while (n--) {
		int ca = (unsigned char)*a++;
		int cb = (unsigned char)*b++;

		if (ca >= 'A' && ca <= 'Z')
			ca += 32;
		if (cb >= 'A' && cb <= 'Z')
			cb += 32;
		if (ca != cb)
			return ca - cb;
	}
	return 0;
}

static int ci_equal(const char *a, const char *b)
{
	while (*a && *b) {
		int ca = *a++, cb = *b++;

		if (ca >= 'A' && ca <= 'Z')
			ca += 'a' - 'A';
		if (cb >= 'A' && cb <= 'Z')
			cb += 'a' - 'A';
		if (ca != cb)
			return 0;
	}
	return *a == *b;
}

static void path_normalize(const char *in, char *out, size_t size)
{
	char work[IO_PATH_MAX];
	size_t len = 0;
	const char *p = in;
	int comps = 0;
	char *starts[64];

	if (size < 2)
		return;
	out[0] = '/';
	out[1] = '\0';
	if (!in)
		return;
	while (*p) {
		const char *start;
		size_t n;

		while (*p == '/')
			p++;
		if (!*p)
			break;
		start = p;
		while (*p && *p != '/')
			p++;
		n = (size_t)(p - start);
		if (n == 1 && start[0] == '.')
			continue;
		if (n == 2 && start[0] == '.' && start[1] == '.') {
			if (comps > 0)
				comps--;
			continue;
		}
		if (n >= sizeof(work))
			continue;
		if (comps < 64)
			starts[comps] = (char *)start;
		comps++;
		(void)len;
	}
	{
		int i;
		size_t used = 0;

		out[0] = '\0';
		for (i = 0; i < comps && i < 64; i++) {
			const char *s = starts[i];
			size_t n = 0;

			while (s[n] && s[n] != '/')
				n++;
			if (used + n + 2 >= size)
				break;
			out[used++] = '/';
			memcpy(out + used, s, n);
			used += n;
			out[used] = '\0';
		}
		if (!out[0]) {
			out[0] = '/';
			out[1] = '\0';
		}
	}
}

static void join_normalized(const char *cwd_path, const char *path,
			    char *out, size_t size)
{
	char raw[IO_PATH_MAX * 2];

	if (!path) {
		out[0] = '/';
		out[1] = '\0';
		return;
	}
	if (path[0] == '/') {
		path_normalize(path, out, size);
		return;
	}
	snprintf(raw, sizeof(raw), "%s/%s",
		 cwd_path && cwd_path[0] ? cwd_path : "/", path);
	path_normalize(raw, out, size);
}

static struct io_node *node_by_path(const char *path)
{
	int i;

	for (i = 0; i < io_fs_node_count; i++)
		if (ci_equal(io_fs_nodes[i].path, path))
			return &io_fs_nodes[i];
	return NULL;
}

static struct io_node *node_alloc(const char *path)
{
	struct io_node *in;

	if (io_fs_node_count >= IO_FS_NODES)
		return NULL;
	in = &io_fs_nodes[io_fs_node_count++];
	memset(in, 0, sizeof(*in));
	strncpy(in->path, path, sizeof(in->path) - 1);
	return in;
}

static void node_sync_stat(struct io_node *in)
{
	struct io_stat st;

	if (ironos_stat(in->path, (struct ironos_stat *)&st) < 0)
		return;
	in->size = st.size;
	in->mode = (u16)st.mode;
	in->uid = st.uid;
	in->gid = st.gid;
	in->ino = st.ino;
	memcpy(in->label, st.label, sizeof(in->label));
	in->label[sizeof(in->label) - 1] = '\0';
}

static struct io_node *node_get_parent(const char *path)
{
	char parent[IO_PATH_MAX];
	char *slash;

	if (!strcmp(path, "/"))
		return NULL;
	strncpy(parent, path, sizeof(parent) - 1);
	parent[sizeof(parent) - 1] = '\0';
	slash = strrchr(parent, '/');
	if (!slash)
		return io_fs_root();
	if (slash == parent)
		parent[1] = '\0';
	else
		*slash = '\0';
	{
		struct io_node *p = node_by_path(parent);

		if (!p) {
			struct io_stat st;

			if (ironos_stat(parent, (struct ironos_stat *)&st) < 0)
				return io_fs_root();
			p = node_alloc(parent);
			if (!p)
				return io_fs_root();
			node_sync_stat(p);
			p->parent = node_get_parent(parent);
		}
		return p;
	}
}

static void dentry_attach(struct io_node *parent, struct io_node *child)
{
	struct io_dentry *d;
	const char *base;

	if (!parent || !child || parent == child)
		return;
	base = strrchr(child->path, '/');
	base = base ? base + 1 : child->path;
	if (!base[0])
		return;
	child->parent = parent;
	for (d = parent->children; d; d = d->next)
		if (ci_equal(d->name, base)) {
			d->inode = child;
			return;
		}
	if (io_fs_dentry_count >= (int)ARRAY_SIZE(io_fs_dentries))
		return;
	d = &io_fs_dentries[io_fs_dentry_count++];
	memset(d, 0, sizeof(*d));
	strncpy(d->name, base, IO_NAME_MAX);
	d->inode = child;
	d->next = parent->children;
	parent->children = d;
}

struct io_node *io_fs_root(void)
{
	struct io_node *root;

	if (io_fs_root_ready)
		return &io_fs_nodes[0];
	root = node_alloc("/");
	root->mode = IO_NODE_DIR | 0755;
	root->ino = 1;
	root->uid = 0;
	root->gid = 0;
	strcpy(root->label, "root_t");
	io_fs_root_ready = 1;
	/* Seed the fixed top-level directories so path_of() can render them. */
	{
		static const char *const dirs[] = { "/disk", "/iron", "/iron/cfg",
						    "/iron/apps", "/c" };

		for (int i = 0; i < (int)ARRAY_SIZE(dirs); i++)
			(void)io_fs_lookup(dirs[i], root);
	}
	return root;
}

static struct io_node *node_lookup_abs(const char *path)
{
	struct io_stat st;
	struct io_node *in;

	if (ironos_stat(path, (struct ironos_stat *)&st) < 0)
		return NULL;
	in = node_by_path(path);
	if (!in) {
		in = node_alloc(path);
		if (!in)
			return NULL;
	}
	node_sync_stat(in);
	in->parent = node_get_parent(path);
	if (in->parent && in->parent != in)
		dentry_attach(in->parent, in);
	return in;
}

struct io_node *io_fs_lookup(const char *path, struct io_node *cwd)
{
	char abs[IO_PATH_MAX];
	const char *base = cwd && cwd->path[0] ? cwd->path : "/";
	struct io_node *in;

	if (!path)
		return NULL;
	join_normalized(base, path, abs, sizeof(abs));
	if (!abs[0])
		strcpy(abs, "/");
	if (!strcmp(abs, "/"))
		return io_fs_root();
	in = node_lookup_abs(abs);
	return in;
}

struct io_node *io_fs_child(struct io_node *dir, const char *name)
{
	char abs[IO_PATH_MAX];

	if (!dir || !name || !name[0])
		return NULL;
	if (!strcmp(name, "."))
		return dir;
	if (!strcmp(name, ".."))
		return dir->parent ? dir->parent : io_fs_root();
	join_normalized(dir->path, name, abs, sizeof(abs));
	{
		struct io_node *in = node_lookup_abs(abs);

		if (in)
			dentry_attach(dir, in);
		return in;
	}
}

struct io_node *io_fs_root_lookup(struct io_node *dir, const char *name)
{
	return io_fs_child(dir, name);
}

struct io_node *io_fs_root_create(struct io_node *dir, const char *name, u16 mode)
{
	char abs[IO_PATH_MAX];

	if (!dir || !name)
		return NULL;
	join_normalized(dir->path, name, abs, sizeof(abs));
	if (IO_IS_DIR(mode)) {
		if (ironos_mkdir(abs) < 0 && !io_fs_lookup(abs, NULL))
			return NULL;
	} else {
		long h = ironos_file_open(abs, IO_OPEN_WRITE |
					 IO_OPEN_CREATE | IO_OPEN_READ);

		if (h < 0)
			return NULL;
		(void)ironos_file_close(h);
	}
	return io_fs_lookup(abs, NULL);
}

static void io_fs_invalidate_descendants(const char *path)
{
	int i;
	size_t len = strlen(path);

	for (i = 0; i < io_fs_node_count; i++) {
		struct io_node *n = &io_fs_nodes[i];

		if (ci_equal(n->path, path) ||
		    (strlen(n->path) > len && !strncasecmp_local(n->path, path,
								 len) &&
		     n->path[len] == '/')) {
			/* Detach from parent child list lazily; mark missing. */
			n->mode = 0;
		}
	}
}

int io_fs_readdir(struct io_node *dir, int (*cb)(const char *name, void *arg),
		void *arg)
{
	char name[IO_NAME_MAX + 1];
	unsigned long i = 0;

	if (!dir || !IO_IS_DIR(dir->mode))
		return -ENOTDIR;
	while (ironos_readdir(dir->path, i++, name, sizeof(name)) > 0) {
		struct io_node *child;
		int ret;

		if (!strcmp(name, ".") || !strcmp(name, ".."))
			continue;
		child = io_fs_child(dir, name);
		(void)child;
		ret = cb(name, arg);
		if (ret)
			return ret;
	}
	return 0;
}

int io_fs_mkdir(struct io_node *cwd, const char *path)
{
	char abs[IO_PATH_MAX];
	const char *base = cwd && cwd->path[0] ? cwd->path : "/";
	long r;

	if (!path)
		return -EINVAL;
	join_normalized(base, path, abs, sizeof(abs));
	r = ironos_mkdir(abs);
	if (r < 0)
		return (int)r;
	io_sysinfo_expire();
	return 0;
}

struct io_node *io_fs_create_file(struct io_node *cwd, const char *path)
{
	char abs[IO_PATH_MAX];
	const char *base = cwd && cwd->path[0] ? cwd->path : "/";
	long h;

	if (!path)
		return NULL;
	join_normalized(base, path, abs, sizeof(abs));
	h = ironos_file_open(abs, IO_OPEN_WRITE | IO_OPEN_CREATE |
			     IO_OPEN_READ);
	if (h < 0) {
		/* Creation may fail if the file exists; return its inode. */
		struct io_node *existing = io_fs_lookup(abs, NULL);

		return existing;
	}
	(void)ironos_file_close(h);
	io_sysinfo_expire();
	return io_fs_lookup(abs, NULL);
}

int io_fs_unlink(struct io_node *cwd, const char *path)
{
	char abs[IO_PATH_MAX];
	long r;

	if (!path)
		return -EINVAL;
	join_normalized(cwd && cwd->path[0] ? cwd->path : "/", path, abs,
			sizeof(abs));
	r = ironos_unlink(abs);
	if (r < 0)
		return (int)r;
	io_fs_invalidate_descendants(abs);
	io_sysinfo_expire();
	return 0;
}

int io_fs_rmdir(struct io_node *cwd, const char *path)
{
	char abs[IO_PATH_MAX];
	long r;

	if (!path)
		return -EINVAL;
	join_normalized(cwd && cwd->path[0] ? cwd->path : "/", path, abs,
			sizeof(abs));
	r = ironos_rmdir(abs);
	if (r < 0)
		return (int)r;
	io_fs_invalidate_descendants(abs);
	io_sysinfo_expire();
	return 0;
}

int io_fs_rename(struct io_node *cwd, const char *oldpath, const char *newpath)
{
	char oldabs[IO_PATH_MAX], newabs[IO_PATH_MAX];
	const char *base = cwd && cwd->path[0] ? cwd->path : "/";
	long r;

	if (!oldpath || !newpath)
		return -EINVAL;
	join_normalized(base, oldpath, oldabs, sizeof(oldabs));
	join_normalized(base, newpath, newabs, sizeof(newabs));
	r = ironos_rename(oldabs, newabs);
	if (r < 0)
		return (int)r;
	io_fs_invalidate_descendants(oldabs);
	io_fs_invalidate_descendants(newabs);
	io_sysinfo_expire();
	return 0;
}

ssize_t io_fs_read_at(struct io_node *inode, void *buf, size_t count, u64 pos)
{
	long h;
	long n;
	ssize_t total = 0;

	if (!inode || !IO_IS_FILE(inode->mode))
		return -EISDIR;
	if (!count)
		return 0;
	h = ironos_file_open(inode->path, IO_OPEN_READ);
	if (h < 0)
		return (ssize_t)h;
	if (ironos_file_seek(h, (long)pos, IO_SEEK_SET) < 0) {
		(void)ironos_file_close(h);
		return -EIO;
	}
	n = ironos_file_read(h, buf, count);
	(void)ironos_file_close(h);
	if (n < 0)
		return (ssize_t)n;
	total = (ssize_t)n;
	return total;
}

ssize_t io_fs_write_at(struct io_node *inode, const void *buf, size_t count, u64 pos)
{
	long h;
	long n;

	if (!inode || !IO_IS_FILE(inode->mode))
		return -EFAULT;
	if (!count)
		return 0;
	h = ironos_file_open(inode->path, IO_OPEN_WRITE);
	if (h < 0)
		return (ssize_t)h;
	if (ironos_file_seek(h, (long)pos, IO_SEEK_SET) < 0) {
		(void)ironos_file_close(h);
		return -EIO;
	}
	n = ironos_file_write(h, buf, count);
	(void)ironos_file_close(h);
	if (n < 0)
		return (ssize_t)n;
	if (pos + (u64)n > inode->size)
		inode->size = pos + (u64)n;
	return (ssize_t)n;
}

int io_fs_truncate(struct io_node *inode, u64 size)
{
	long h;

	if (!inode || !IO_IS_FILE(inode->mode))
		return -EINVAL;
	if (size == inode->size)
		return 0;
	if (size != 0) {
		/* Grow with zeroes or shrink only via rewrite from offset 0. */
		if (size > inode->size) {
			u64 grow = size - inode->size;
			u8 *zeros = io_mem_zalloc((size_t)grow);

			if (!zeros)
				return -ENOMEM;
			if (io_fs_write_at(inode, zeros, (size_t)grow, inode->size) !=
			    (ssize_t)grow) {
				io_mem_free(zeros);
				return -EIO;
			}
			io_mem_free(zeros);
			return 0;
		}
	}
	h = ironos_file_open(inode->path, IO_OPEN_WRITE | IO_OPEN_TRUNC);
	if (h < 0)
		return (int)h;
	(void)ironos_file_close(h);
	inode->size = 0;
	return 0;
}

int io_fs_chmod(struct io_node *inode, u16 mode)
{
	int r;

	if (!inode)
		return -EINVAL;
	r = (int)ironos_chmod(inode->path, mode);
	if (r < 0)
		return r;
	inode->mode = (u16)((inode->mode & IO_NODE_TYPE_MASK) | (mode & 07777));
	return 0;
}

int io_fs_chown(struct io_node *inode, u32 uid, u32 gid)
{
	int r;

	if (!inode)
		return -EINVAL;
	r = (int)ironos_chown(inode->path, uid, gid);
	if (r < 0)
		return r;
	inode->uid = uid;
	inode->gid = gid;
	return 0;
}

int io_fs_set_label(struct io_node *inode, const char *label)
{
	int r;

	if (!inode || !label)
		return -EINVAL;
	r = (int)ironos_setlabel(inode->path, label);
	if (r < 0)
		return r;
	strncpy(inode->label, label, sizeof(inode->label) - 1);
	inode->label[sizeof(inode->label) - 1] = '\0';
	return 0;
}

const char *io_fs_basename(const char *path)
{
	const char *base = path;

	if (!path)
		return "";
	while (*path) {
		if (*path == '/')
			base = path + 1;
		path++;
	}
	return base;
}

long io_file_open(const char *path, unsigned int flags)
{
	return ironos_file_open(path, flags);
}

long io_file_read(long handle, void *buffer, size_t length)
{
	return ironos_file_read(handle, buffer, length);
}

long io_file_write(long handle, const void *buffer, size_t length)
{
	return ironos_file_write(handle, buffer, length);
}

long io_file_close(long handle)
{
	return ironos_file_close(handle);
}

long io_file_seek(long handle, long offset, int whence)
{
	return ironos_file_seek(handle, offset, whence);
}

int io_fsync(long handle)
{
	return (int)ironos_fsync(handle);
}

int io_sync(void)
{
	return (int)ironos_sync();
}

int io_flock(long handle, int op)
{
	return (int)ironos_flock(handle, op);
}

int io_fs_statfs(const char *path, struct io_statfs *out)
{
	if (!path || !out)
		return -EINVAL;
	return (int)ironos_statfs(path, (struct ironos_statfs *)out);
}

int io_stat(const char *path, struct io_stat *out)
{
	if (!path || !out)
		return -EINVAL;
	return (int)ironos_stat(path, (struct ironos_stat *)out);
}

long io_readdir(const char *path, unsigned long index, char *name,
		size_t size)
{
	return ironos_readdir(path, index, name, size);
}

int io_mkdir(const char *path)
{
	return (int)ironos_mkdir(path);
}

int io_unlink(const char *path)
{
	return (int)ironos_unlink(path);
}

int io_rmdir(const char *path)
{
	return (int)ironos_rmdir(path);
}

int io_rename(const char *oldpath, const char *newpath)
{
	return (int)ironos_rename(oldpath, newpath);
}

int io_chdir(const char *path)
{
	return (int)ironos_chdir(path);
}

long io_getcwd(char *buf, size_t size)
{
	return ironos_getcwd(buf, size);
}

long io_chmod(const char *path, u32 mode)
{
	return ironos_chmod(path, mode);
}

long io_chown(const char *path, u32 uid, u32 gid)
{
	return ironos_chown(path, uid, gid);
}

long io_setlabel(const char *path, const char *label)
{
	return ironos_setlabel(path, label);
}

int io_umask(unsigned int mask)
{
	return (int)ironos_umask(mask);
}

