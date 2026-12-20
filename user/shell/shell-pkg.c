/* SPDX-License-Identifier: GPL-2.0 */
#include <ironos/syscall.h>
#include <kernel/errno.h>
#include <kernel/fs.h>
#include <kernel/mexi.h>
#include <kernel/pkgdb.h>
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
	const char *kind = "app";
	const char *name;
	u64 pos = 0;
	char buffer[1024];
	int ret;

	if (security_current_cred()->uid != 0) {
		printk("install: requires root\n");
		return;
	}
	if (argc < 2 || argc > 3 ||
	    (argc == 3 && strcmp(argv[2], "app") &&
	     strcmp(argv[2], "lib"))) {
		printk("usage: install <source-file> [app|lib]\n");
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
	if (!strcmp(kind, "app"))
		strcpy(parent_path, "/iron/apps");
	else
		strcpy(parent_path, "/iron/libs");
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
	ret = vfs_chmod(dest, !strcmp(kind, "app") ? 0755 : 0644);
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
		!strcmp(kind, "app") ? "/iron/apps" : "/iron/libs",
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

static void package_list_database(void)
{
	struct pkgdb db;
	u64 i;

	if (pkgdb_load(&db) < 0) {
		printk("pkg: cannot load package database\n");
		return;
	}
	if (!db.count)
		printk("  no packages\n");
	for (i = 0; i < db.count; i++) {
		printk("  %s %s (%llu files, %llu dependencies)\n",
		       db.packages[i].name, db.packages[i].version,
		       (unsigned long long)db.packages[i].file_count,
		       (unsigned long long)db.packages[i].dependency_count);
	}
	pkgdb_free(&db);
}

static int package_remove(const char *name)
{
	struct pkgdb db;
	struct pkgdb_package *package;
	u64 i;
	int ret;

	ret = pkgdb_load(&db);
	if (ret < 0)
		return ret;
	package = pkgdb_find(&db, name);
	if (!package) {
		pkgdb_free(&db);
		return -ENOENT;
	}
	if (pkgdb_package_used(&db, name)) {
		pkgdb_free(&db);
		return -EBUSY;
	}
	for (i = 0; i < package->file_count; i++) {
		char path[PATH_MAX];

		snprintf(path, sizeof(path), "%s%s",
			 package->files[i].kind == 1 ?
			 "/iron/apps/" : "/iron/libs/",
			 package->files[i].name);
		ret = vfs_unlink(ramfs_root(), path);
		if (ret < 0 && ret != -ENOENT) {
			pkgdb_free(&db);
			return ret;
		}
	}
	ret = pkgdb_remove(&db, name);
	if (ret < 0) {
		pkgdb_free(&db);
		return ret;
	}
	ret = pkgdb_save(&db);
	pkgdb_free(&db);
	return ret;
}

static int package_info(const char *name)
{
	struct pkgdb db;
	struct pkgdb_package *package;
	u64 i;
	int ret;

	ret = pkgdb_load(&db);
	if (ret < 0)
		return ret;
	package = pkgdb_find(&db, name);
	if (!package) {
		pkgdb_free(&db);
		return -ENOENT;
	}
	printk("package: %s %s\n", package->name, package->version);
	for (i = 0; i < package->file_count; i++) {
		printk("  %s %s\n",
		       package->files[i].kind == MEXI_FILE_APP ? "app" : "lib",
		       package->files[i].name);
	}
	for (i = 0; i < package->dependency_count; i++) {
		printk("  depends %s %s\n", package->dependencies[i].name,
		       package->dependencies[i].version);
	}
	pkgdb_free(&db);
	return 0;
}

void cmd_pkg(struct inode *cwd, int argc, char **argv)
{
	char path[PATH_MAX];
	int ret;

	(void)cwd;
	if (argc == 3 && !strcmp(argv[1], "install")) {
		if (argv[2][0] == '/' || vfs_lookup_path(argv[2], cwd))
			cmd_mexi_install(cwd, argv[2]);
		else
			(void)pkg_repo_install(argv[2], NULL);
		return;
	}
	if (argc == 4 && !strcmp(argv[1], "install") &&
	    argv[2][0] != '/' && !vfs_lookup_path(argv[2], cwd)) {
		(void)pkg_repo_install(argv[2], argv[3]);
		return;
	}
	if (argc == 6 && !strcmp(argv[1], "create")) {
		cmd_mexi_create(cwd, argv[2], argv[3], argv[4], argv[5]);
		return;
	}
	if (argc == 4 && !strcmp(argv[1], "fetch")) {
		cmd_pkg_fetch(argv[2], argv[3]);
		return;
	}
	if (argc >= 3 && !strcmp(argv[1], "repo")) {
		cmd_pkg_repo(cwd, argc - 1, argv + 1);
		return;
	}
	if (argc == 2 && !strcmp(argv[1], "upgrade")) {
		char *repo_argv[2] = { "repo", "update" };

		cmd_pkg_repo(cwd, 2, repo_argv);
		return;
	}
	if ((argc == 2 || argc == 3) && !strcmp(argv[1], "search")) {
		cmd_pkg_repo_search(argc == 3 ? argv[2] : "");
		return;
	}
	if (argc == 3 && !strcmp(argv[1], "info") &&
	    package_name_valid(argv[2])) {
		if (package_info(argv[2]) == 0)
			return;
		ret = pkg_repo_show_entry(argv[2], NULL);
		if (ret < 0)
			printk("pkg: package %s is not installed or listed\n",
			       argv[2]);
		return;
	}
	if (argc == 2 && !strcmp(argv[1], "policy")) {
		printk("package policy:\n");
		printk("  formats: only app and lib records; no scripts or hooks\n");
		printk("  paths: single file names, no directories or dot entries\n");
		printk("  modes: apps 0755, libraries 0644, label public_content_t\n");
		printk("  privilege: install/remove/repo changes require root\n");
		printk("  integrity: CRC32 payload, Ed25519 metadata, SHA-256 fetch\n");
		return;
	}
	if (argc == 2 && !strcmp(argv[1], "list")) {
		printk("installed packages:\n");
		package_list_database();
		return;
	}
	if (argc == 3 && !strcmp(argv[1], "remove") &&
	    package_name_valid(argv[2])) {
		if (security_current_cred()->uid != 0) {
			printk("pkg: remove requires root\n");
			return;
		}
		ret = package_remove(argv[2]);
		if (ret < 0)
			printk("pkg: cannot remove %s (%d)\n", argv[2], ret);
		else
			printk("removed package %s\n", argv[2]);
		return;
	}
	if (argc != 4 || strcmp(argv[1], "remove") ||
	    (strcmp(argv[2], "app") && strcmp(argv[2], "lib")) ||
	    !package_name_valid(argv[3])) {
		printk("usage: pkg create <name> <version> <manifest> <output> | "
		       "pkg list | pkg install <archive|name> [version] | "
		       "pkg fetch <http-url> <sha256> | "
		       "pkg search [text] | pkg info <name> | pkg upgrade | "
		       "pkg policy | "
		       "pkg repo add <http-url> <ed25519-public-key> | "
		       "pkg repo list | pkg repo remove <url|index> | "
		       "pkg repo update | "
		       "pkg remove <name> | "
		       "pkg remove <app|lib> <name>\n");
		return;
	}
	if (security_current_cred()->uid != 0) {
		printk("pkg: remove requires root\n");
		return;
	}
	snprintf(path, sizeof(path), "/iron/%s/%s",
			 !strcmp(argv[2], "app") ? "apps" : "libs", argv[3]);
	ret = vfs_unlink(ramfs_root(), path);
	if (ret < 0 && ret != -ENOENT) {
		printk("pkg: cannot remove %s (%d)\n", path, ret);
		return;
	}
	{
		struct pkgdb db;
		u32 kind = !strcmp(argv[2], "app") ? MEXI_FILE_APP :
			    MEXI_FILE_LIB;

		if (pkgdb_load(&db) == 0) {
			if (pkgdb_remove_file(&db, kind, argv[3]) == 0 &&
			    pkgdb_save(&db) < 0)
				printk("pkg: package database update failed\n");
			pkgdb_free(&db);
		}
	}
	printk("removed %s\n", path);
}

void cmd_run(int argc, char **argv)
{
	static const char prefix[] = "/iron/apps/";
	static const char builtin_prefix[] = "/bin/";
	char path[PATH_MAX];
	char builtin_path[PATH_MAX];
	const char *exec_path;
	size_t length;
	size_t i;
	int has_slash = 0;
	int use_builtin = 0;
	int background = 0;
	int ret;

	if (argc >= 3 && !strcmp(argv[argc - 1], "&")) {
		background = 1;
		argc--;
	}
	if (argc < 2) {
		printk("usage: run <program> [args...] [&]\n");
		return;
	}
	for (i = 0; argv[1][i]; i++) {
		if (argv[1][i] == '/') {
			has_slash = 1;
			break;
		}
	}
	if (has_slash) {
		length = strlen(argv[1]);
		if (length >= sizeof(path)) {
			printk("run: path too long\n");
			return;
		}
		memcpy(path, argv[1], length + 1);
	} else {
		length = strlen(argv[1]);
		if (sizeof(prefix) - 1 + length >= sizeof(path)) {
			printk("run: name too long\n");
			return;
		}
		memcpy(path, prefix, sizeof(prefix) - 1);
		memcpy(path + sizeof(prefix) - 1, argv[1], length + 1);
		if (!vfs_lookup_path(path, ramfs_root())) {
			if (sizeof(builtin_prefix) - 1 + length >=
			    sizeof(builtin_path)) {
				printk("run: name too long\n");
				return;
			}
			memcpy(builtin_path, builtin_prefix, sizeof(builtin_prefix) - 1);
			memcpy(builtin_path + sizeof(builtin_prefix) - 1, argv[1],
			       length + 1);
			use_builtin = 1;
		}
	}
	exec_path = use_builtin ? builtin_path : path;
	{
		struct task *self = task_current();
		u32 parent = self ? self->pid : TASK_PARENT_NONE;

		if (background) {
			ret = user_exec(exec_path, argc - 1, argv + 1);
			if (ret < 0)
				printk("run: cannot start %s (%d)\n", exec_path, ret);
			else
				printk("run: %s started in background (pid %d)\n",
				       argv[1], ret);
			return;
		}
		ironos_tty_set_fg(0);
		shell_job_prepare();
		ret = user_exec_waited(exec_path, argc - 1, argv + 1, parent);
		if (ret < 0) {
			shell_job_cancel();
			printk("run: cannot start %s (%d)\n", exec_path, ret);
			return;
		}
		shell_job_start((u32)ret, argv[1]);
	}
}
