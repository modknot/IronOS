#include <ironos/io/io.h>
/* SPDX-License-Identifier: GPL-2.0 */
#include <ironos/io/console.h>
#include <ironos/io/errno.h>
#include <ironos/io/storage.h>
#include <ironos/io/fs.h>
#include <ironos/io/print.h>
#include <ironos/io/process.h>
#include <ironos/io/auth.h>
#include <ironos/io/string.h>
#include <ironos/io/types.h>

#include "shell.h"

static int print_dir_entry(const char *name, void *arg)
{
	struct io_node *dir = arg;
	struct io_node *inode = io_fs_child(dir, name);

	if (!inode)
		return 0;

	io_print("%s%s\n", name, IO_IS_DIR(inode->mode) ? "/" : "");

	return 0;
}

void cmd_ls(struct io_node *cwd, int argc, char **argv)
{
	struct io_node *target;
	const char *path = argc > 1 ? argv[1] : ".";

	target = io_fs_lookup(path, cwd);

	if (!target) {
		io_print("ls: %s: no such file or directory\n", path);
		return;
	}

	if (IO_IS_DIR(target->mode))
		io_fs_readdir(target, print_dir_entry, target);
	else
		io_print("%s\n", io_fs_basename(path));
}

void cmd_cat(struct io_node *cwd, int argc, char **argv)
{
	struct io_node *inode;
	char buf[512];
	ssize_t n;
	u64 pos = 0;

	if (argc < 2) {
		while ((n = io_console_read(buf, sizeof(buf))) > 0)
			io_console_write(buf, (size_t)n);
		return;
	}

	inode = io_fs_lookup(argv[1], cwd);
	if (!inode) {
		io_print("cat: %s: no such file or directory\n", argv[1]);
		return;
	}

	if (!IO_IS_FILE(inode->mode)) {
		io_print("cat: %s: is a directory\n", argv[1]);
		return;
	}

	while ((n = io_fs_read_at(inode, buf, sizeof(buf), pos)) > 0) {
		io_console_write(buf, (size_t)n);
		pos += (u64)n;
	}

	if (n < 0)
		io_print("cat: %s: %s\n", argv[1], strerror((int)n));

	io_print("\n");
}

void cmd_echo(struct io_node *cwd, int argc, char **argv)
{
	char line[SHELL_LINE_MAX];
	char *outfile = NULL;
	size_t len = 0;
	int append = 0;
	int i;

	for (i = 1; i < argc; i++) {
		if (!strcmp(argv[i], ">") || !strcmp(argv[i], ">>")) {
			if (i + 1 >= argc) {
				io_print("echo: missing redirection target\n");
				return;
			}
			append = !strcmp(argv[i], ">>");
			outfile = argv[i + 1];
			argc = i;
			break;
		}
	}

	for (i = 1; i < argc; i++) {
		size_t n = strlen(argv[i]);

		if (len + n + 2 >= sizeof(line))
			break;

		if (i > 1)
			line[len++] = ' ';

		memcpy(line + len, argv[i], n);
		len += n;
	}

	line[len] = '\0';

	if (outfile) {
		struct io_node *inode = io_fs_lookup(outfile, cwd);
		ssize_t ret;
		u64 write_pos = 0;

		if (!inode)
			inode = io_fs_create_file(cwd, outfile);
		if (!inode) {
			io_print("echo: cannot create %s\n", outfile);
			return;
		}
		if (!append) {
			ret = io_fs_truncate(inode, 0);
			if (ret < 0) {
				io_print("echo: %s: %s\n", outfile,
				       strerror((int)ret));
				return;
			}
		} else {
			write_pos = inode->size;
		}
		line[len++] = '\n';
		ret = io_fs_write_at(inode, line, len, write_pos);
		if (ret != (ssize_t)len) {
			io_print("echo: %s: %s\n", outfile,
			       strerror(ret < 0 ? (int)ret : -EIO));
			return;
		}
	} else {
		io_print("%s\n", line);
	}
}

void cmd_mkdir(struct io_node *cwd, int argc, char **argv)
{
	int ret;

	if (argc < 2) {
		io_print("usage: mkdir <dir>\n");
		return;
	}

	ret = io_fs_mkdir(cwd, argv[1]);
	if (ret < 0)
		io_print("mkdir: %s: %s\n", argv[1], strerror(ret));
}

void cmd_touch(struct io_node *cwd, int argc, char **argv)
{
	struct io_node *inode;

	if (argc < 2) {
		io_print("usage: touch <file>\n");
		return;
	}

	inode = io_fs_lookup(argv[1], cwd);
	if (!inode)
		inode = io_fs_create_file(cwd, argv[1]);

	if (!inode)
		io_print("touch: cannot create %s\n", argv[1]);
}

void cmd_rm(struct io_node *cwd, int argc, char **argv)
{
	struct io_node *target;
	int ret;

	if (argc < 2) {
		io_print("usage: rm <file>\n");
		return;
	}

	target = io_fs_lookup(argv[1], cwd);
	if (target && IO_IS_DIR(target->mode))
		ret = io_fs_rmdir(cwd, argv[1]);
	else
		ret = io_fs_unlink(cwd, argv[1]);
	if (ret < 0)
		io_print("rm: %s: %s\n", argv[1], strerror(ret));
}

void cmd_rmdir(struct io_node *cwd, int argc, char **argv)
{
	int ret;

	if (argc < 2) {
		io_print("usage: rmdir <dir>\n");
		return;
	}
	ret = io_fs_rmdir(cwd, argv[1]);
	if (ret < 0)
		io_print("rmdir: %s: %s\n", argv[1], strerror(ret));
}

void cmd_stat(struct io_node *cwd, int argc, char **argv)
{
	struct io_node *inode;

	if (argc < 2) {
		io_print("usage: stat <path>\n");
		return;
	}

	inode = io_fs_lookup(argv[1], cwd);
	if (!inode) {
		io_print("stat: %s: no such file or directory\n", argv[1]);
		return;
	}

	io_print("inode: %llu\n", (unsigned long long)inode->ino);
	io_print("mode: %04o (%s)\n", inode->mode & 07777,
	       IO_IS_DIR(inode->mode) ? "directory" : "regular");
	io_print("owner: %u:%u\n", inode->uid, inode->gid);
	io_print("label: %s\n", inode->label);
	io_print("size: %llu bytes\n", (unsigned long long)inode->size);
}

static int parse_octal_mode(const char *text, u16 *mode)
{
	u32 value = 0;

	if (!text || !*text)
		return -EINVAL;
	while (*text) {
		if (*text < '0' || *text > '7')
			return -EINVAL;
		value = value * 8 + (u32)(*text++ - '0');
		if (value > 07777)
			return -EINVAL;
	}
	*mode = (u16)value;
	return 0;
}

void cmd_chmod(struct io_node *cwd, int argc, char **argv)
{
	struct io_node *inode;
	u16 mode;
	int ret;

	if (argc < 3 || parse_octal_mode(argv[1], &mode) < 0) {
		io_print("usage: chmod <octal-mode> <path>\n");
		return;
	}
	inode = io_fs_lookup(argv[2], cwd);
	if (!inode) {
		io_print("chmod: %s: no such file or permission denied\n", argv[2]);
		return;
	}
	ret = io_fs_chmod(inode, mode);
	if (ret < 0)
		io_print("chmod: %s: %s\n", argv[2], strerror(ret));
}

void cmd_chown(struct io_node *cwd, int argc, char **argv)
{
	struct io_node *inode;
	char owner_group[32];
	char *separator;
	u32 uid;
	u32 gid;
	int ret;

	if (argc < 3 || strlen(argv[1]) >= sizeof(owner_group)) {
		io_print("usage: chown <uid[:gid]> <path>\n");
		return;
	}
	strcpy(owner_group, argv[1]);
	separator = strchr(owner_group, ':');
	if (separator)
		*separator++ = '\0';
	if (shell_parse_uint(owner_group, &uid) < 0) {
		io_print("chown: invalid uid\n");
		return;
	}
	inode = io_fs_lookup(argv[2], cwd);
	if (!inode) {
		io_print("chown: %s: no such file or permission denied\n", argv[2]);
		return;
	}
	gid = inode->gid;
	if (separator && shell_parse_uint(separator, &gid) < 0) {
		io_print("chown: invalid gid\n");
		return;
	}
	ret = io_fs_chown(inode, uid, gid);
	if (ret < 0)
		io_print("chown: %s: %s\n", argv[2], strerror(ret));
}

void cmd_id(void)
{
	struct io_cred *cred = io_auth_cred();
	u32 i;

	if (!cred)
		return;
	io_print("uid=%u gid=%u groups=", cred->uid, cred->gid);
	io_print("%u", cred->gid);
	for (i = 0; i < cred->group_count; i++)
		io_print(",%u", cred->groups[i]);
	io_print(" domain=%s\n", cred->domain);
}

void cmd_umask(int argc, char **argv)
{
	size_t i;
	u32 value = 0;

	if (argc == 1) {
		io_print("%04o\n", io_auth_umask());
		return;
	}
	if (strlen(argv[1]) > 4) {
		io_print("umask: expected octal mode\n");
		return;
	}
	for (i = 0; argv[1][i]; i++) {
		if (argv[1][i] < '0' || argv[1][i] > '7') {
			io_print("umask: expected octal mode\n");
			return;
		}
		value = value * 8 + (u32)(argv[1][i] - '0');
	}
	if (value > 0777) {
		io_print("umask: mode out of range\n");
		return;
	}
	(void)io_umask(value);
}

void cmd_label(struct io_node *cwd, int argc, char **argv)
{
	struct io_node *inode;
	int ret;

	if (argc < 2) {
		io_print("usage: label <path> [type]\n");
		return;
	}
	inode = io_fs_lookup(argv[1], cwd);
	if (!inode) {
		io_print("label: %s: no such file or permission denied\n", argv[1]);
		return;
	}
	if (argc == 2) {
		io_print("%s\n", inode->label);
		return;
	}
	ret = io_fs_set_label(inode, argv[2]);
	if (ret < 0)
		io_print("label: %s: %s\n", argv[1], strerror(ret));
}

void cmd_policy(struct io_node *cwd, int argc, char **argv)
{
	char path[IO_PATH_MAX];
	long ret;

	(void)cwd;
	if (argc == 2 && !strcmp(argv[1], "status")) {
		ret = io_sysctl(IO_SYSCTL_POLICY_STATUS, NULL, NULL, 0);
		io_print("policy: %s\n", ret > 0 ? "enforcing" :
		       "invalid (fail-closed)");
		return;
	}
	if (argc != 3 || strcmp(argv[1], "load")) {
		io_print("usage: policy status | policy load <path>\n");
		return;
	}
	strncpy(path, argv[2], sizeof(path) - 1);
	path[sizeof(path) - 1] = '\0';
	ret = io_sysctl(IO_SYSCTL_POLICY_LOAD, path, NULL, 0);
	if (ret < 0)
		io_print("policy: rejected (%s)\n", strerror((int)ret));
	else
		io_print("policy: loaded and enforcing\n");
}

void cmd_cd(struct io_node *cwd, int argc, char **argv)
{
	struct io_node *target;

	if (argc < 2 || !strcmp(argv[1], "/")) {
		shell_cwd = io_fs_root();
		return;
	}

	target = io_fs_lookup(argv[1], cwd);
	if (!target) {
		io_print("cd: %s: no such file or directory\n", argv[1]);
		return;
	}

	if (!IO_IS_DIR(target->mode)) {
		io_print("cd: %s: not a directory\n", argv[1]);
		return;
	}
	if (io_auth_permission(target, IO_MAY_EXEC) < 0) {
		io_print("cd: %s: permission denied\n", argv[1]);
		return;
	}

	shell_cwd = target;
}

void cmd_pwd(struct io_node *cwd)
{
	char path[IO_PATH_MAX];

	path_of(cwd, path, sizeof(path));
	io_print("%s\n", path);
}

static int fat_list_cb(const char *name, u64 size, u8 attr, void *arg)
{
	io_print("  %s%s  %llu bytes\n", name, (attr & 0x10) ? "/" : "",
	       (unsigned long long)size);
	return 0;
}

void cmd_fatls(void)
{
	if (!fat32_ready()) {
		io_print("fatls: no fat32 volume\n");
		return;
	}

	io_print("/\n");
	fat32_list("/", fat_list_cb, 0);
}

void cmd_fatcat(struct io_node *cwd, int argc, char **argv)
{
	char buf[1024];
	int n;

	(void)cwd;

	if (argc < 2) {
		io_print("usage: fatcat <file>\n");
		return;
	}

	n = fat32_read(argv[1], buf, sizeof(buf) - 1);
	if (n < 0) {
		io_print("fatcat: %s: %s\n", argv[1], strerror(n));
		return;
	}

	buf[n] = '\0';
	io_print("%s\n", buf);
}

void cmd_fatput(int argc, char **argv)
{
	char text[256];
	size_t len = 0;
	int i;
	int n;

	if (argc < 3) {
		io_print("usage: fatput <file> <text>\n");
		return;
	}

	if (!fat32_ready()) {
		io_print("fatput: no fat32 volume\n");
		return;
	}

	for (i = 2; i < argc; i++) {
		size_t n = strlen(argv[i]);

		if (len + n + 2 >= sizeof(text))
			break;
		if (i > 2)
			text[len++] = ' ';
		memcpy(text + len, argv[i], n);
		len += n;
	}
	text[len] = '\0';

	n = fat32_write(argv[1], text, (u32)len);
	if (n < 0)
		io_print("fatput: %s: %s\n", argv[1], strerror(n));
	else
		io_print("fatput: wrote %u bytes to %s\n", (unsigned int)len, argv[1]);
}

struct fatfs_scan {
	const char *want;
	int found;
};

static int fatfs_scan_cb(const char *name, void *arg)
{
	struct fatfs_scan *scan = arg;

	if (!strcmp(name, scan->want))
		scan->found = 1;
	return 0;
}

void cmd_fatfs(void)
{
	struct io_node *disk;
	struct io_node *dir;
	struct io_node *file;
	struct fatfs_scan scan;
	char text[] = "hello";
	char buf[16];
	int ret = 0;

	disk = io_fs_lookup("/disk", shell_cwd);
	if (!disk || !IO_IS_DIR(disk->mode)) {
		io_print("fatfs: /disk is not mounted\n");
		return;
	}

	if (io_fs_mkdir(disk, "FSTEST") < 0)
		ret = -1;
	dir = io_fs_lookup("/disk/FSTEST", shell_cwd);
	if (!dir || io_fs_mkdir(dir, "SUB") < 0)
		ret = -2;
	if (io_fs_mkdir(disk, "FSTEST/Long Folder Name") < 0)
		ret = -7;

	file = io_fs_create_file(shell_cwd, "/disk/FSTEST/A.TXT");
	if (!file || io_fs_write_at(file, text, 5, 0) != 5)
		ret = -3;
	if (io_fs_unlink(shell_cwd, "/disk/FSTEST/A.TXT") < 0)
		ret = -4;

	file = io_fs_create_file(shell_cwd, "/disk/FSTEST/R.TXT");
	if (!file || io_fs_write_at(file, "rename", 6, 0) != 6)
		ret = -16;
	if (io_fs_rename(shell_cwd, "/disk/FSTEST/R.TXT",
		       "/disk/FSTEST/Renamed File.txt") < 0)
		ret = -17;
	if (io_fs_lookup("/disk/FSTEST/R.TXT", shell_cwd))
		ret = -18;
	file = io_fs_lookup("/disk/FSTEST/Renamed File.txt", shell_cwd);
	if (!file) {
		ret = -19;
	} else {
		memset(buf, 0, sizeof(buf));
		if (io_fs_read_at(file, buf, sizeof(buf), 0) != 6 ||
		    memcmp(buf, "rename", 6))
			ret = -19;
	}
	if (io_fs_rename(shell_cwd, "/disk/FSTEST/Renamed File.txt",
		       "/disk/FSTEST/Long Folder Name/R2.TXT") < 0)
		ret = -20;
	if (!io_fs_lookup("/disk/FSTEST/Long Folder Name/R2.TXT",
			     shell_cwd))
		ret = -21;
	if (io_fs_rename(shell_cwd, "/disk/FSTEST/SUB",
		       "/disk/FSTEST/Long Folder Name/SUB2") < 0)
		ret = -22;
	if (!io_fs_lookup("/disk/FSTEST/Long Folder Name/SUB2",
			     shell_cwd))
		ret = -23;
	if (io_fs_lookup("/disk/FSTEST/SUB", shell_cwd))
		ret = -24;
	if (io_fs_rename(shell_cwd, "/disk/FSTEST/Long Folder Name/SUB2",
		       "/disk/FSTEST/SUB") < 0)
		ret = -25;
	if (io_fs_rename(shell_cwd, "/disk/FSTEST/Long Folder Name/R2.TXT",
		       "/disk/FSTEST/R2.TXT") < 0)
		ret = -26;
	if (io_fs_unlink(shell_cwd, "/disk/FSTEST/R2.TXT") < 0)
		ret = -27;

	file = io_fs_create_file(shell_cwd,
			       "/disk/FSTEST/Long Folder Name/Deep File.txt");
	if (!file || io_fs_write_at(file, text, 5, 0) != 5)
		ret = -8;
	file = io_fs_lookup("/disk/FSTEST/Long Folder Name/Deep File.txt",
			       shell_cwd);
	if (!file)
		ret = -9;
	else {
		struct io_node *lower = io_fs_lookup(
			"/disk/FSTEST/long folder name/DEEP FILE.TXT",
			shell_cwd);

		if (!lower || lower->ino != file->ino)
			ret = -9;
	}
	memset(buf, 0, sizeof(buf));
	if (!file || io_fs_read_at(file, buf, sizeof(buf), 0) != 5 ||
	    memcmp(buf, text, 5))
		ret = -10;
	scan.want = "Deep File.txt";
	scan.found = 0;
	dir = io_fs_lookup("/disk/FSTEST/Long Folder Name", shell_cwd);
	if (!dir)
		ret = -11;
	else
		io_fs_readdir(dir, fatfs_scan_cb, &scan);
	if (!scan.found)
		ret = -12;
	if (io_fs_unlink(shell_cwd,
		       "/disk/FSTEST/Long Folder Name/Deep File.txt") < 0)
		ret = -13;
	if (io_fs_rmdir(shell_cwd, "/disk/FSTEST/Long Folder Name") < 0)
		ret = -14;
	if (io_fs_lookup("/disk/FSTEST/Long Folder Name", shell_cwd))
		ret = -15;

	if (io_fs_rmdir(shell_cwd, "/disk/FSTEST/SUB") < 0)
		ret = -5;
	if (io_fs_rmdir(shell_cwd, "/disk/FSTEST") < 0)
		ret = -6;

	io_print("fatfs: %s (mkdir/lfn/subdir/write/read/rename/unlink/rmdir)\n",
	       ret ? "FAIL" : "PASS");
	if (ret)
		io_print("fatfs: failed step %d\n", -ret);
}

static char ntfs_test_name[IO_NAME_MAX + 1];

static int ntfs_pick_file(const char *name, void *arg)
{
	struct io_node *dir = arg;
	struct io_node *inode;

	if (ntfs_test_name[0])
		return -1;

	inode = io_fs_child(dir, name);
	if (inode && IO_IS_FILE(inode->mode) && inode->size > 16) {
		strncpy(ntfs_test_name, name, IO_NAME_MAX);
		ntfs_test_name[IO_NAME_MAX] = '\0';
		return -1;
	}

	return 0;
}

void cmd_ntfsw(void)
{
	struct io_node *dir;
	struct io_node *file;
	char path[IO_PATH_MAX];
	char before[32];
	char after[32];
	const char mark[] = "IRONOS-NTFS";
	const char *mount = "/d";
	ssize_t n;
	int i;

	for (i = 0; i < 3; i++) {
		static const char *candidates[] = { "/c", "/d", "/e" };

		dir = io_fs_lookup(candidates[i], shell_cwd);
		if (dir && IO_IS_DIR(dir->mode)) {
			mount = candidates[i];
			break;
		}
	}

	if (!mount) {
		io_print("ntfsw: no NTFS mount\n");
		return;
	}
	if (!dir || !IO_IS_DIR(dir->mode)) {
		io_print("ntfsw: /c /d /e are not NTFS mounts\n");
		return;
	}

	ntfs_test_name[0] = '\0';
	io_fs_readdir(dir, ntfs_pick_file, dir);
	if (!ntfs_test_name[0]) {
		io_print("ntfsw: no regular file larger than 16 bytes under %s\n",
		       mount);
		return;
	}

	snprintf(path, sizeof(path), "%s/%s", mount, ntfs_test_name);
	file = io_fs_lookup(path, shell_cwd);
	if (!file) {
		io_print("ntfsw: lookup failed\n");
		return;
	}

	n = io_fs_read_at(file, before, sizeof(before), 0);
	if (n < 0) {
		io_print("ntfsw: read failed: %s\n", strerror((int)n));
		return;
	}
	if (n >= (int)sizeof(before))
		n = sizeof(before) - 1;
	before[n] = '\0';

	if (io_fs_write_at(file, mark, sizeof(mark) - 1, 0) != (ssize_t)(sizeof(mark) - 1)) {
		io_print("ntfsw: write failed\n");
		return;
	}

	n = io_fs_read_at(file, after, sizeof(after), 0);
	if (n < 0)
		return;
	if (n >= (int)sizeof(after))
		n = sizeof(after) - 1;
	after[n] = '\0';

	if (memcmp(after, mark, sizeof(mark) - 1)) {
		io_print("ntfsw: verification failed\n");
		return;
	}

	io_print("ntfsw: PASS %s persisted=%d size=%llu\n", ntfs_test_name,
	       !memcmp(before, mark, sizeof(mark) - 1),
	       (unsigned long long)file->size);
}


