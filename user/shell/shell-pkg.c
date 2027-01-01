/* SPDX-License-Identifier: GPL-2.0 */
#include <ironos/io/io.h>
#include <ironos/io/errno.h>
#include <ironos/io/fs.h>
#include <ironos/io/mexi.h>
#include <ironos/io/pkgdb.h>
#include <ironos/io/print.h>
#include <ironos/io/process.h>
#include <ironos/io/process.h>
#include <ironos/io/auth.h>
#include <ironos/io/string.h>

#include "shell.h"

static int package_name_valid(const char *name)
{
	size_t i;
	size_t length;

	if (!name || !*name)
		return 0;
	length = strlen(name);
	if (length > IO_NAME_MAX || !strcmp(name, ".") || !strcmp(name, ".."))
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
	struct io_node *dir = io_fs_lookup(path, io_fs_root());
	int ret;

	if (dir)
		return IO_IS_DIR(dir->mode) ? 0 : -ENOTDIR;
	ret = io_fs_mkdir(io_fs_root(), path);
	if (ret < 0 && ret != -EEXIST)
		return ret;
	dir = io_fs_lookup(path, io_fs_root());
	if (!dir || !IO_IS_DIR(dir->mode))
		return -ENOENT;
	return io_fs_chmod(dir, 0755);
}

void cmd_install(struct io_node *cwd, int argc, char **argv)
{
	struct io_node *source;
	struct io_node *dest;
	char dest_path[IO_PATH_MAX];
	char parent_path[IO_PATH_MAX];
	const char *kind = "app";
	const char *name;
	u64 pos = 0;
	char buffer[1024];
	int ret;

	if (io_auth_cred()->uid != 0) {
		io_print("install: requires overlord\n");
		return;
	}
	if (argc < 2 || argc > 3 ||
	    (argc == 3 && strcmp(argv[2], "app") &&
	     strcmp(argv[2], "lib"))) {
		io_print("usage: install <source-file> [app|lib]\n");
		return;
	}
	if (argc == 3)
		kind = argv[2];
	source = io_fs_lookup(argv[1], cwd);
	if (!source || !IO_IS_FILE(source->mode)) {
		io_print("install: source is not a regular file\n");
		return;
	}
	if (!source->size) {
		io_print("install: source file is empty\n");
		return;
	}
	name = io_fs_basename(argv[1]);
	if (!package_name_valid(name)) {
		io_print("install: invalid file name\n");
		return;
	}
	if (!strcmp(kind, "app"))
		strcpy(parent_path, "/iron/apps");
	else
		strcpy(parent_path, "/iron/libs");
	ret = ensure_package_dir(parent_path);
	if (ret < 0) {
		io_print("install: package storage unavailable (%d)\n", ret);
		return;
	}
	snprintf(dest_path, sizeof(dest_path), "%s/%s", parent_path, name);
	if (io_fs_lookup(dest_path, io_fs_root())) {
		io_print("install: %s already exists\n", dest_path);
		return;
	}
	dest = io_fs_create_file(io_fs_root(), dest_path);
	if (!dest) {
		io_print("install: cannot create %s\n", dest_path);
		return;
	}
	while (pos < source->size) {
		size_t count = sizeof(buffer);
		ssize_t n;

		if (count > source->size - pos)
			count = (size_t)(source->size - pos);
		n = io_fs_read_at(source, buffer, count, pos);
		if (n <= 0) {
			ret = n < 0 ? (int)n : -EIO;
			goto rollback;
		}
		if (io_fs_write_at(dest, buffer, (size_t)n, pos) != n) {
			ret = -EIO;
			goto rollback;
		}
		pos += (u64)n;
	}
	ret = io_fs_chmod(dest, !strcmp(kind, "app") ? 0755 : 0644);
	if (ret < 0)
		goto rollback;
	ret = io_fs_set_label(dest, "public_content_t");
	if (ret < 0)
		goto rollback;
	io_print("installed %s to %s\n", name, dest_path);
	return;

rollback:
	(void)io_fs_unlink(io_fs_root(), dest_path);
	io_print("install: failed to write %s (%d)\n", dest_path, ret);
}

static int list_package(const char *name, void *arg)
{
	const char *kind = arg;
	struct io_node *dir = io_fs_lookup(
		!strcmp(kind, "app") ? "/iron/apps" : "/iron/libs",
		io_fs_root());
	struct io_node *inode = dir ? io_fs_child(dir, name) : NULL;

	if (inode && IO_IS_FILE(inode->mode))
		io_print("  %s/%s (%llu bytes)\n", kind, name,
		       (unsigned long long)inode->size);
	return 0;
}

static void package_list_dir(const char *path, const char *kind)
{
	struct io_node *dir = io_fs_lookup(path, io_fs_root());

	if (!dir) {
		io_print("  %s: empty\n", kind);
		return;
	}
	if (io_fs_readdir(dir, list_package, (void *)kind) < 0)
		io_print("  %s: cannot read directory\n", kind);
}

static void package_list_database(void)
{
	struct pkgdb db;
	u64 i;

	if (pkgdb_load(&db) < 0) {
		io_print("pkg: cannot load package database\n");
		return;
	}
	if (!db.count)
		io_print("  no packages\n");
	for (i = 0; i < db.count; i++) {
		io_print("  %s %s (%llu files, %llu dependencies)\n",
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
		char path[IO_PATH_MAX];

		snprintf(path, sizeof(path), "%s%s",
			 package->files[i].kind == 1 ?
			 "/iron/apps/" : "/iron/libs/",
			 package->files[i].name);
		ret = io_fs_unlink(io_fs_root(), path);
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
	io_print("package: %s %s\n", package->name, package->version);
	for (i = 0; i < package->file_count; i++) {
		io_print("  %s %s\n",
		       package->files[i].kind == MEXI_FILE_APP ? "app" : "lib",
		       package->files[i].name);
	}
	for (i = 0; i < package->dependency_count; i++) {
		io_print("  depends %s %s\n", package->dependencies[i].name,
		       package->dependencies[i].version);
	}
	pkgdb_free(&db);
	return 0;
}

void cmd_pkg(struct io_node *cwd, int argc, char **argv)
{
	char path[IO_PATH_MAX];
	int ret;

	(void)cwd;
	if (argc == 3 && !strcmp(argv[1], "install")) {
		if (argv[2][0] == '/' || io_fs_lookup(argv[2], cwd))
			cmd_mexi_install(cwd, argv[2]);
		else
			(void)pkg_repo_install(argv[2], NULL);
		return;
	}
	if (argc == 4 && !strcmp(argv[1], "install") &&
	    argv[2][0] != '/' && !io_fs_lookup(argv[2], cwd)) {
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
			io_print("pkg: package %s is not installed or listed\n",
			       argv[2]);
		return;
	}
	if (argc == 3 && !strcmp(argv[1], "rollback") &&
	    package_name_valid(argv[2])) {
		if (io_auth_cred()->uid != 0) {
			io_print("pkg: rollback requires overlord\n");
			return;
		}
		ret = pkg_rollback_restore(argv[2]);
		if (ret < 0)
			io_print("pkg: rollback %s failed (%d)\n", argv[2], ret);
		else
			io_print("rolled back package %s\n", argv[2]);
		return;
	}
	if (argc == 2 && !strcmp(argv[1], "policy")) {
		io_print("package policy:\n");
		io_print("  formats: only app and lib records; no scripts or hooks\n");
		io_print("  paths: single file names, no directories or dot entries\n");
		io_print("  modes: apps 0755, libraries 0644, label public_content_t\n");
		io_print("  privilege: install/remove/repo changes require overlord\n");
		io_print("  integrity: CRC32 payload, Ed25519 metadata, SHA-256 fetch\n");
		return;
	}
	if (argc == 2 && !strcmp(argv[1], "list")) {
		io_print("installed packages:\n");
		package_list_database();
		return;
	}
	if (argc == 3 && !strcmp(argv[1], "remove") &&
	    package_name_valid(argv[2])) {
		if (io_auth_cred()->uid != 0) {
			io_print("pkg: remove requires overlord\n");
			return;
		}
		ret = package_remove(argv[2]);
		if (ret < 0)
			io_print("pkg: cannot remove %s (%d)\n", argv[2], ret);
		else
			io_print("removed package %s\n", argv[2]);
		return;
	}
	if (argc != 4 || strcmp(argv[1], "remove") ||
	    (strcmp(argv[2], "app") && strcmp(argv[2], "lib")) ||
	    !package_name_valid(argv[3])) {
		io_print("usage: pkg create <name> <version> <manifest> <output> | "
		       "pkg list | pkg install <archive|name> [version] | "
		       "pkg fetch <http-url> <sha256> | "
		       "pkg search [text] | pkg info <name> | pkg upgrade | "
		       "pkg rollback <name> | "
		       "pkg policy | "
		       "pkg repo add <http-url> <ed25519-public-key> | "
		       "pkg repo list | pkg repo remove <url|index> | "
		       "pkg repo update | "
		       "pkg remove <name> | "
		       "pkg remove <app|lib> <name>\n");
		return;
	}
	if (io_auth_cred()->uid != 0) {
		io_print("pkg: remove requires overlord\n");
		return;
	}
	snprintf(path, sizeof(path), "/iron/%s/%s",
			 !strcmp(argv[2], "app") ? "apps" : "libs", argv[3]);
	ret = io_fs_unlink(io_fs_root(), path);
	if (ret < 0 && ret != -ENOENT) {
		io_print("pkg: cannot remove %s (%d)\n", path, ret);
		return;
	}
	{
		struct pkgdb db;
		u32 kind = !strcmp(argv[2], "app") ? MEXI_FILE_APP :
			    MEXI_FILE_LIB;

		if (pkgdb_load(&db) == 0) {
			if (pkgdb_remove_file(&db, kind, argv[3]) == 0 &&
			    pkgdb_save(&db) < 0)
				io_print("pkg: package database update failed\n");
			pkgdb_free(&db);
		}
	}
	io_print("removed %s\n", path);
}

void cmd_run(int argc, char **argv)
{
	static const char prefix[] = "/iron/apps/";
	static const char builtin_prefix[] = "/bin/";
	char path[IO_PATH_MAX];
	char builtin_path[IO_PATH_MAX];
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
		io_print("usage: run <program> [args...] [&]\n");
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
			io_print("run: path too long\n");
			return;
		}
		memcpy(path, argv[1], length + 1);
	} else {
		length = strlen(argv[1]);
		if (sizeof(prefix) - 1 + length >= sizeof(path)) {
			io_print("run: name too long\n");
			return;
		}
		memcpy(path, prefix, sizeof(prefix) - 1);
		memcpy(path + sizeof(prefix) - 1, argv[1], length + 1);
		if (!io_fs_lookup(path, io_fs_root())) {
			if (sizeof(builtin_prefix) - 1 + length >=
			    sizeof(builtin_path)) {
				io_print("run: name too long\n");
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
		struct io_process *self = io_process_self();
		u32 parent = self ? self->pid : IO_PARENT_NONE;

		if (background) {
			ret = io_exec(exec_path, argc - 1, argv + 1);
			if (ret < 0)
				io_print("run: cannot start %s (%d)\n", exec_path, ret);
			else
				io_print("run: %s started in background (pid %d)\n",
				       argv[1], ret);
			return;
		}
		if (shell_noninteractive) {
			unsigned int code = 0;

			ret = io_exec(exec_path, argc - 1, argv + 1);
			if (ret < 0) {
				io_print("run: cannot start %s (%d)\n",
					 exec_path, ret);
				shell_last_status = 127;
				return;
			}
			if (io_wait((long)ret, &code) > 0)
				shell_last_status = (int)code;
			return;
		}
		io_tty_set_foreground(0);
		shell_job_prepare();
		ret = io_exec_wait(exec_path, argc - 1, argv + 1, parent);
		if (ret < 0) {
			shell_job_cancel();
			io_print("run: cannot start %s (%d)\n", exec_path, ret);
			return;
		}
		shell_job_start((u32)ret, argv[1]);
	}
}
