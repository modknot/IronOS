/* SPDX-License-Identifier: GPL-2.0 */
#include <kernel/console.h>
#include <kernel/errno.h>
#include <kernel/fat32.h>
#include <kernel/fs.h>
#include <kernel/printk.h>
#include <kernel/string.h>
#include <kernel/types.h>

#include "shell.h"

static int print_dir_entry(const char *name, void *arg)
{
	struct inode *dir = arg;
	struct inode *inode = vfs_lookup_child(dir, name);

	if (!inode)
		return 0;

	printk("%s%s\n", name, S_ISDIR(inode->mode) ? "/" : "");

	return 0;
}

void cmd_ls(struct inode *cwd, int argc, char **argv)
{
	struct inode *target;
	const char *path = argc > 1 ? argv[1] : ".";

	target = vfs_lookup_path(path, cwd);

	if (!target) {
		printk("ls: %s: no such file or directory\n", path);
		return;
	}

	if (S_ISDIR(target->mode))
		vfs_readdir(target, print_dir_entry, target);
	else
		printk("%s\n", vfs_basename(path));
}

void cmd_cat(struct inode *cwd, int argc, char **argv)
{
	struct inode *inode;
	char buf[512];
	ssize_t n;
	u64 pos = 0;

	if (argc < 2) {
		printk("usage: cat <file>\n");
		return;
	}

	inode = vfs_lookup_path(argv[1], cwd);
	if (!inode) {
		printk("cat: %s: no such file or directory\n", argv[1]);
		return;
	}

	if (!S_ISREG(inode->mode)) {
		printk("cat: %s: is a directory\n", argv[1]);
		return;
	}

	while ((n = vfs_read(inode, buf, sizeof(buf), pos)) > 0) {
		console_write(buf, (size_t)n);
		pos += (u64)n;
	}

	if (n < 0)
		printk("cat: %s: %s\n", argv[1], strerror((int)n));

	printk("\n");
}

void cmd_echo(struct inode *cwd, int argc, char **argv)
{
	char line[SHELL_LINE_MAX];
	char *outfile = NULL;
	size_t len = 0;
	int i;

	for (i = 1; i < argc; i++) {
		if (!strcmp(argv[i], ">")) {
			if (i + 1 >= argc) {
				printk("echo: missing redirection target\n");
				return;
			}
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
		struct inode *inode = vfs_lookup_path(outfile, cwd);
		ssize_t ret;

		if (!inode)
			inode = vfs_create_file(cwd, outfile);
		if (!inode) {
			printk("echo: cannot create %s\n", outfile);
			return;
		}
		ret = vfs_truncate(inode, 0);
		if (ret < 0) {
			printk("echo: %s: %s\n", outfile, strerror((int)ret));
			return;
		}
		ret = vfs_write(inode, line, len, 0);
		if (ret < 0) {
			printk("echo: %s: %s\n", outfile, strerror((int)ret));
			return;
		}
	} else {
		printk("%s\n", line);
	}
}

void cmd_mkdir(struct inode *cwd, int argc, char **argv)
{
	int ret;

	if (argc < 2) {
		printk("usage: mkdir <dir>\n");
		return;
	}

	ret = vfs_mkdir(cwd, argv[1]);
	if (ret < 0)
		printk("mkdir: %s: %s\n", argv[1], strerror(ret));
}

void cmd_touch(struct inode *cwd, int argc, char **argv)
{
	struct inode *inode;

	if (argc < 2) {
		printk("usage: touch <file>\n");
		return;
	}

	inode = vfs_lookup_path(argv[1], cwd);
	if (!inode)
		inode = vfs_create_file(cwd, argv[1]);

	if (!inode)
		printk("touch: cannot create %s\n", argv[1]);
}

void cmd_rm(struct inode *cwd, int argc, char **argv)
{
	int ret;

	if (argc < 2) {
		printk("usage: rm <file>\n");
		return;
	}

	ret = vfs_unlink(cwd, argv[1]);
	if (ret < 0)
		printk("rm: %s: %s\n", argv[1], strerror(ret));
}

void cmd_stat(struct inode *cwd, int argc, char **argv)
{
	struct inode *inode;

	if (argc < 2) {
		printk("usage: stat <path>\n");
		return;
	}

	inode = vfs_lookup_path(argv[1], cwd);
	if (!inode) {
		printk("stat: %s: no such file or directory\n", argv[1]);
		return;
	}

	printk("inode: %llu\n", (unsigned long long)inode->ino);
	printk("mode: 0x%x (%s)\n", inode->mode,
	       S_ISDIR(inode->mode) ? "directory" : "regular");
	printk("size: %llu bytes\n", (unsigned long long)inode->size);
}

void cmd_cd(struct inode *cwd, int argc, char **argv)
{
	struct inode *target;

	if (argc < 2 || !strcmp(argv[1], "/")) {
		shell_cwd = ramfs_root();
		return;
	}

	target = vfs_lookup_path(argv[1], cwd);
	if (!target) {
		printk("cd: %s: no such file or directory\n", argv[1]);
		return;
	}

	if (!S_ISDIR(target->mode)) {
		printk("cd: %s: not a directory\n", argv[1]);
		return;
	}

	shell_cwd = target;
}

void cmd_pwd(struct inode *cwd)
{
	char path[PATH_MAX];

	path_of(cwd, path, sizeof(path));
	printk("%s\n", path);
}

static int fat_list_cb(const char *name, u64 size, u8 attr, void *arg)
{
	printk("  %s%s  %llu bytes\n", name, (attr & 0x10) ? "/" : "",
	       (unsigned long long)size);
	return 0;
}

void cmd_fatls(void)
{
	if (!fat32_ready()) {
		printk("fatls: no fat32 volume\n");
		return;
	}

	printk("/\n");
	fat32_list("/", fat_list_cb, 0);
}

void cmd_fatcat(struct inode *cwd, int argc, char **argv)
{
	char buf[1024];
	int n;

	(void)cwd;

	if (argc < 2) {
		printk("usage: fatcat <file>\n");
		return;
	}

	n = fat32_read(argv[1], buf, sizeof(buf) - 1);
	if (n < 0) {
		printk("fatcat: %s: %s\n", argv[1], strerror(n));
		return;
	}

	buf[n] = '\0';
	printk("%s\n", buf);
}

void cmd_fatput(int argc, char **argv)
{
	char text[256];
	size_t len = 0;
	int i;
	int n;

	if (argc < 3) {
		printk("usage: fatput <file> <text>\n");
		return;
	}

	if (!fat32_ready()) {
		printk("fatput: no fat32 volume\n");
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
		printk("fatput: %s: %s\n", argv[1], strerror(n));
	else
		printk("fatput: wrote %u bytes to %s\n", (unsigned int)len, argv[1]);
}

void cmd_fatfs(void)
{
	struct inode *disk;
	struct inode *dir;
	struct inode *file;
	char text[] = "hello";
	int ret = 0;

	disk = vfs_lookup_path("/disk", shell_cwd);
	if (!disk || !S_ISDIR(disk->mode)) {
		printk("fatfs: /disk is not mounted\n");
		return;
	}

	if (vfs_mkdir(disk, "FSTEST") < 0)
		ret = -1;
	dir = vfs_lookup_path("/disk/FSTEST", shell_cwd);
	if (!dir || vfs_mkdir(dir, "SUB") < 0)
		ret = -2;

	file = vfs_create_file(shell_cwd, "/disk/FSTEST/A.TXT");
	if (!file || vfs_write(file, text, 5, 0) != 5)
		ret = -3;

	if (vfs_unlink(shell_cwd, "/disk/FSTEST/A.TXT") < 0)
		ret = -4;
	if (vfs_unlink(shell_cwd, "/disk/FSTEST/SUB") < 0)
		ret = -5;
	if (vfs_unlink(shell_cwd, "/disk/FSTEST") < 0)
		ret = -6;

	printk("fatfs: %s (mkdir/write/unlink empty dir)\n",
	       ret ? "FAIL" : "PASS");
}

static char ntfs_test_name[NAME_MAX + 1];

static int ntfs_pick_file(const char *name, void *arg)
{
	struct inode *dir = arg;
	struct inode *inode;

	if (ntfs_test_name[0])
		return -1;

	inode = vfs_lookup_child(dir, name);
	if (inode && S_ISREG(inode->mode) && inode->size > 16) {
		strncpy(ntfs_test_name, name, NAME_MAX);
		ntfs_test_name[NAME_MAX] = '\0';
		return -1;
	}

	return 0;
}

void cmd_ntfsw(void)
{
	struct inode *dir;
	struct inode *file;
	char path[PATH_MAX];
	char before[32];
	char after[32];
	const char mark[] = "IRONOS-NTFS";
	const char *mount = "/d";
	ssize_t n;
	int i;

	for (i = 0; i < 3; i++) {
		static const char *candidates[] = { "/c", "/d", "/e" };

		dir = vfs_lookup_path(candidates[i], shell_cwd);
		if (dir && S_ISDIR(dir->mode)) {
			mount = candidates[i];
			break;
		}
	}

	if (!mount) {
		printk("ntfsw: no NTFS mount\n");
		return;
	}
	if (!dir || !S_ISDIR(dir->mode)) {
		printk("ntfsw: /c /d /e are not NTFS mounts\n");
		return;
	}

	ntfs_test_name[0] = '\0';
	vfs_readdir(dir, ntfs_pick_file, dir);
	if (!ntfs_test_name[0]) {
		printk("ntfsw: no regular file larger than 16 bytes under %s\n",
		       mount);
		return;
	}

	snprintf(path, sizeof(path), "%s/%s", mount, ntfs_test_name);
	file = vfs_lookup_path(path, shell_cwd);
	if (!file) {
		printk("ntfsw: lookup failed\n");
		return;
	}

	n = vfs_read(file, before, sizeof(before), 0);
	if (n < 0) {
		printk("ntfsw: read failed: %s\n", strerror((int)n));
		return;
	}
	if (n >= (int)sizeof(before))
		n = sizeof(before) - 1;
	before[n] = '\0';

	if (vfs_write(file, mark, sizeof(mark) - 1, 0) != (ssize_t)(sizeof(mark) - 1)) {
		printk("ntfsw: write failed\n");
		return;
	}

	n = vfs_read(file, after, sizeof(after), 0);
	if (n < 0)
		return;
	if (n >= (int)sizeof(after))
		n = sizeof(after) - 1;
	after[n] = '\0';

	if (memcmp(after, mark, sizeof(mark) - 1)) {
		printk("ntfsw: verification failed\n");
		return;
	}

	printk("ntfsw: PASS %s persisted=%d size=%llu\n", ntfs_test_name,
	       !memcmp(before, mark, sizeof(mark) - 1),
	       (unsigned long long)file->size);
}


