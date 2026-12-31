/* SPDX-License-Identifier: GPL-2.0 */
#include <ironos/io/io.h>
#include <ironos/io/errno.h>
#include <ironos/io/print.h>
#include <ironos/io/fs.h>
#include <ironos/io/string.h>

#include "shell.h"

#define FU_BUF 1024

static int fu_join(const char *dir, const char *name, char *out, size_t cap)
{
	int n = snprintf(out, cap, "%s%s%s", dir,
			 dir && dir[0] && dir[strlen(dir) - 1] == '/' ? "" : "/",
			 name);

	return n > 0 && (size_t)n < cap ? 0 : -EINVAL;
}

static int fu_basename(const char *path, char *out, size_t cap)
{
	const char *slash = strrchr(path, '/');
	const char *name = slash ? slash + 1 : path;

	if (!name[0] || !strcmp(name, ".") || !strcmp(name, ".."))
		return -EINVAL;
	snprintf(out, cap, "%s", name);
	return 0;
}

static int fu_target(struct io_node *cwd, const char *src_path,
		     const char *dst_path, char *out, size_t cap)
{
	struct io_node *dst = io_fs_lookup(dst_path, cwd);
	struct io_node *src = io_fs_lookup(src_path, cwd);
	char base[IO_NAME_MAX + 1];

	if (!src || fu_basename(src->path, base, sizeof(base)) < 0)
		return -ENOENT;
	if (dst) {
		if (IO_IS_DIR(dst->mode))
			return fu_join(dst->path, base, out, cap);
		snprintf(out, cap, "%s", dst->path);
		return 0;
	}
	{
		char parent[IO_PATH_MAX];
		struct io_node *p;
		const char *slash = strrchr(dst_path, '/');
		char name[IO_NAME_MAX + 1];

		if (slash) {
			size_t len = (size_t)(slash - dst_path);

			if (len >= sizeof(parent))
				return -EINVAL;
			if (!len)
				strcpy(parent, "/");
			else {
				memcpy(parent, dst_path, len);
				parent[len] = '\0';
			}
			snprintf(name, sizeof(name), "%s", slash + 1);
			p = io_fs_lookup(parent, cwd);
		} else {
			p = cwd;
			snprintf(name, sizeof(name), "%s", dst_path);
		}
		if (!p || !IO_IS_DIR(p->mode) || !name[0])
			return -ENOENT;
		return fu_join(p->path, name, out, cap);
	}
}

static int fu_copy_file(struct io_node *src, const char *dst_abs)
{
	static char buf[FU_BUF];
	struct io_node *dst = io_fs_lookup(dst_abs, NULL);
	u64 pos = 0;
	ssize_t n;
	int ret;

	if (!dst || !IO_IS_FILE(dst->mode))
		dst = io_fs_create_file(io_fs_root(), dst_abs);
	if (!dst || !IO_IS_FILE(dst->mode))
		return -EIO;
	ret = io_fs_truncate(dst, 0);
	if (ret < 0)
		return ret;
	while ((n = io_fs_read_at(src, buf, sizeof(buf), pos)) > 0) {
		ssize_t w = io_fs_write_at(dst, buf, (size_t)n, pos);

		if (w != n)
			return w < 0 ? (int)w : -EIO;
		pos += (u64)n;
	}
	return n < 0 ? (int)n : 0;
}

struct fu_copy_ctx {
	struct io_node *dir;
	const char *dst;
	int recursive;
	int files;
	int error;
};

static int fu_copy_tree(struct io_node *src, const char *dst_abs, int recursive);

static int fu_copy_cb(const char *name, void *arg)
{
	struct fu_copy_ctx *ctx = arg;
	struct io_node *child;
	char dst[IO_PATH_MAX];
	int ret;

	if (!strcmp(name, ".") || !strcmp(name, ".."))
		return 0;
	child = io_fs_child(ctx->dir, name);
	if (!child)
		return 0;
	if (!ctx->recursive && IO_IS_DIR(child->mode))
		return 0;
	ret = fu_join(ctx->dst, name, dst, sizeof(dst));
	if (ret < 0) {
		ctx->error = ret;
		return 1;
	}
	ret = fu_copy_tree(child, dst, ctx->recursive);
	if (ret < 0) {
		ctx->error = ret;
		return 1;
	}
	return 0;
}

static int fu_copy_tree(struct io_node *src, const char *dst_abs, int recursive)
{
	struct io_node *dst;
	struct fu_copy_ctx ctx;
	int ret;

	if (IO_IS_FILE(src->mode)) {
		ret = fu_copy_file(src, dst_abs);
		return ret;
	}
	if (!IO_IS_DIR(src->mode) || !recursive)
		return -EISDIR;
	dst = io_fs_lookup(dst_abs, NULL);
	if (!dst) {
		ret = io_fs_mkdir(io_fs_root(), dst_abs);
		if (ret < 0)
			return ret;
		dst = io_fs_lookup(dst_abs, NULL);
	}
	if (!dst || !IO_IS_DIR(dst->mode))
		return -ENOTDIR;
	ctx.dir = src;
	ctx.dst = dst_abs;
	ctx.recursive = recursive;
	ctx.files = 0;
	ctx.error = 0;
	io_fs_readdir(src, fu_copy_cb, &ctx);
	return ctx.error;
}

void cmd_cp(struct io_node *cwd, int argc, char **argv)
{
	int recursive = 0;
	int i = 1;
	char dst[IO_PATH_MAX];
	struct io_node *src;
	int ret;

	while (i < argc && argv[i][0] == '-' && argv[i][1]) {
		if (!strcmp(argv[i], "-r") || !strcmp(argv[i], "-R"))
			recursive = 1;
		else {
			io_print("usage: cp [-r] <src> <dst>\n");
			return;
		}
		i++;
	}
	if (argc - i < 2) {
		io_print("usage: cp [-r] <src> <dst>\n");
		return;
	}
	src = io_fs_lookup(argv[i], cwd);
	if (!src) {
		io_print("cp: %s: no such file or directory\n", argv[i]);
		return;
	}
	if (IO_IS_DIR(src->mode) && !recursive) {
		io_print("cp: %s: is a directory (use -r)\n", argv[i]);
		return;
	}
	ret = fu_target(cwd, argv[i], argv[i + 1], dst, sizeof(dst));
	if (ret == 0)
		ret = fu_copy_tree(src, dst, recursive);
	if (ret < 0)
		io_print("cp: %s -> %s: %s\n", argv[i], argv[i + 1],
			 strerror(ret));
	else
		io_print("cp: %s -> %s\n", argv[i], dst);
}

void cmd_mv(struct io_node *cwd, int argc, char **argv)
{
	char dst[IO_PATH_MAX];
	struct io_node *src;
	int ret;

	if (argc < 3) {
		io_print("usage: mv <src> <dst>\n");
		return;
	}
	src = io_fs_lookup(argv[1], cwd);
	if (!src) {
		io_print("mv: %s: no such file or directory\n", argv[1]);
		return;
	}
	ret = fu_target(cwd, argv[1], argv[2], dst, sizeof(dst));
	if (ret == 0)
		ret = (int)io_rename(src->path, dst);
	if (ret < 0)
		io_print("mv: %s -> %s: %s\n", argv[1], argv[2],
			 strerror(ret));
	else
		io_print("mv: %s -> %s\n", argv[1], dst);
}

struct fu_du_ctx {
	struct io_node *dir;
	u64 total;
	u64 files;
};

static int fu_du_cb(const char *name, void *arg)
{
	struct fu_du_ctx *ctx = arg;
	struct io_node *child;

	if (!strcmp(name, ".") || !strcmp(name, ".."))
		return 0;
	child = io_fs_child(ctx->dir, name);
	if (!child)
		return 0;
	if (IO_IS_DIR(child->mode)) {
		struct fu_du_ctx sub;
		char path[IO_PATH_MAX];

		snprintf(path, sizeof(path), "%s", child->path);
		sub.dir = child;
		sub.total = 0;
		sub.files = 0;
		io_fs_readdir(child, fu_du_cb, &sub);
		ctx->total += sub.total;
		ctx->files += sub.files;
	} else {
		ctx->total += child->size;
		ctx->files++;
	}
	return 0;
}

void cmd_du(struct io_node *cwd, int argc, char **argv)
{
	const char *path = argc > 1 ? argv[1] : ".";
	struct io_node *node = io_fs_lookup(path, cwd);
	struct fu_du_ctx ctx;

	if (!node) {
		io_print("du: %s: no such file or directory\n", path);
		return;
	}
	ctx.dir = node;
	ctx.total = 0;
	ctx.files = 0;
	if (IO_IS_DIR(node->mode)) {
		io_fs_readdir(node, fu_du_cb, &ctx);
	} else {
		ctx.total = node->size;
		ctx.files = 1;
	}
	io_print("%llu KiB  %s (%llu files)\n",
		 (unsigned long long)((ctx.total + 1023) >> 10),
		 node->path, (unsigned long long)ctx.files);
}
