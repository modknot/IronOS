/* SPDX-License-Identifier: GPL-2.0 */
#include <kernel/errno.h>
#include <kernel/fs.h>
#include <kernel/printk.h>
#include <kernel/proc.h>
#include <kernel/sched.h>
#include <kernel/security.h>
#include <kernel/string.h>

#include "shell.h"

static int package_name_valid(const char *name)
{
	size_t i;
	size_t length;

	if (!name || !*name)
		return 0;
	length = strlen(name);
	if (length > NAME_MAX || !strcmp(name, ".") || !strcmp(name, ".."))
		return 0;
	for (i = 0; i < length; i++) {
		char c = name[i];

		if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
		      (c >= '0' && c <= '9') || c == '.' || c == '_' ||
		      c == '-'))
			return 0;
	}
	return 1;
}

static int ensure_package_dir(const char *path)
{
	struct inode *dir = vfs_lookup_path(path, ramfs_root());
	int ret;

	if (dir)
		return S_ISDIR(dir->mode) ? 0 : -ENOTDIR;
	ret = vfs_mkdir(ramfs_root(), path);
	if (ret < 0 && ret != -EEXIST)
		return ret;
	dir = vfs_lookup_path(path, ramfs_root());
	if (!dir || !S_ISDIR(dir->mode))
		return -ENOENT;
	return vfs_chmod(dir, 0755);
}

void cmd_install(struct inode *cwd, int argc, char **argv)
{
	struct inode *source;
	struct inode *dest;
	char dest_path[PATH_MAX];
	char parent_path[PATH_MAX];
	const char *kind = "bin";
	const char *name;
	u64 pos = 0;
	char buffer[1024];
	int ret;

	if (security_current_cred()->uid != 0) {
		printk("install: requires root\n");
		return;
	}
	if (argc < 2 || argc > 3 ||
	    (argc == 3 && strcmp(argv[2], "bin") &&
	     strcmp(argv[2], "lib"))) {
		printk("usage: install <source-file> [bin|lib]\n");
		return;
	}
	if (argc == 3)
		kind = argv[2];
	source = vfs_lookup_path(argv[1], cwd);
	if (!source || !S_ISREG(source->mode)) {
		printk("install: source is not a regular file\n");
		return;
	}
	if (!source->size) {
		printk("install: source file is empty\n");
		return;
	}
	name = vfs_basename(argv[1]);
	if (!package_name_valid(name)) {
		printk("install: invalid file name\n");
		return;
	}
	if (!strcmp(kind, "bin"))
		strcpy(parent_path, "/posix/bin");
	else
		strcpy(parent_path, "/posix/lib");
	ret = ensure_package_dir(parent_path);
	if (ret < 0) {
		printk("install: package storage unavailable (%d)\n", ret);
		return;
	}
	snprintf(dest_path, sizeof(dest_path), "%s/%s", parent_path, name);
	if (vfs_lookup_path(dest_path, ramfs_root())) {
		printk("install: %s already exists\n", dest_path);
		return;
	}
	dest = vfs_create_file(ramfs_root(), dest_path);
	if (!dest) {
		printk("install: cannot create %s\n", dest_path);
		return;
	}
	while (pos < source->size) {
		size_t count = sizeof(buffer);
		ssize_t n;

		if (count > source->size - pos)
			count = (size_t)(source->size - pos);
		n = vfs_read(source, buffer, count, pos);
		if (n <= 0) {
			ret = n < 0 ? (int)n : -EIO;
			goto rollback;
		}
		if (vfs_write(dest, buffer, (size_t)n, pos) != n) {
			ret = -EIO;
			goto rollback;
		}
		pos += (u64)n;
	}
	ret = vfs_chmod(dest, !strcmp(kind, "bin") ? 0755 : 0644);
	if (ret < 0)
		goto rollback;
	ret = vfs_set_label(dest, "public_content_t");
	if (ret < 0)
		goto rollback;
	printk("installed %s to %s\n", name, dest_path);
	return;

rollback:
	(void)vfs_unlink(ramfs_root(), dest_path);
	printk("install: failed to write %s (%d)\n", dest_path, ret);
}

static int list_package(const char *name, void *arg)
{
	const char *kind = arg;
	struct inode *dir = vfs_lookup_path(
		!strcmp(kind, "bin") ? "/posix/bin" : "/posix/lib",
		ramfs_root());
	struct inode *inode = dir ? vfs_lookup_child(dir, name) : NULL;

	if (inode && S_ISREG(inode->mode))
		printk("  %s/%s (%llu bytes)\n", kind, name,
		       (unsigned long long)inode->size);
	return 0;
}

static void package_list_dir(const char *path, const char *kind)
{
	struct inode *dir = vfs_lookup_path(path, ramfs_root());

	if (!dir) {
		printk("  %s: empty\n", kind);
		return;
	}
	if (vfs_readdir(dir, list_package, (void *)kind) < 0)
		printk("  %s: cannot read directory\n", kind);
}

void cmd_pkg(struct inode *cwd, int argc, char **argv)
{
	char path[PATH_MAX];
	int ret;

	(void)cwd;
	if (argc == 3 && !strcmp(argv[1], "install")) {
		cmd_ipkg_install(cwd, argv[2]);
		return;
	}
	if (argc == 6 && !strcmp(argv[1], "create")) {
		cmd_ipkg_create(cwd, argv[2], argv[3], argv[4], argv[5]);
		return;
	}
	if (argc == 4 && !strcmp(argv[1], "fetch")) {
		cmd_pkg_fetch(argv[2], argv[3]);
		return;
	}
	if (argc == 2 && !strcmp(argv[1], "list")) {
		printk("installed software:\n");
		package_list_dir("/posix/bin", "bin");
		package_list_dir("/posix/lib", "lib");
		return;
	}
	if (argc != 4 || strcmp(argv[1], "remove") ||
	    (strcmp(argv[2], "bin") && strcmp(argv[2], "lib")) ||
	    !package_name_valid(argv[3])) {
		printk("usage: pkg create <name> <version> <manifest> <output> | "
		       "pkg list | pkg install <archive> | "
		       "pkg fetch <http-url> <sha256> | "
		       "pkg remove <bin|lib> <name>\n");
		return;
	}
	if (security_current_cred()->uid != 0) {
		printk("pkg: remove requires root\n");
		return;
	}
	snprintf(path, sizeof(path), "/posix/%s/%s", argv[2], argv[3]);
	ret = vfs_unlink(ramfs_root(), path);
	if (ret < 0)
		printk("pkg: cannot remove %s (%d)\n", path, ret);
	else
		printk("removed %s\n", path);
}

void cmd_run(int argc, char **argv)
{
	if (argc != 2) {
		printk("usage: run <executable>\n");
		return;
	}
	(void)user_exec(argv[1]);
}
