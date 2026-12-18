/* SPDX-License-Identifier: GPL-2.0 */
#include <kernel/console.h>
#include <kernel/errno.h>
#include <kernel/fat32.h>
#include <kernel/fs.h>
#include <kernel/printk.h>
#include <kernel/sched.h>
#include <kernel/security.h>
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
	int append = 0;
	int i;

	for (i = 1; i < argc; i++) {
		if (!strcmp(argv[i], ">") || !strcmp(argv[i], ">>")) {
			if (i + 1 >= argc) {
				printk("echo: missing redirection target\n");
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
		struct inode *inode = vfs_lookup_path(outfile, cwd);
		ssize_t ret;
		u64 write_pos = 0;

		if (!inode)
			inode = vfs_create_file(cwd, outfile);
		if (!inode) {
			printk("echo: cannot create %s\n", outfile);
			return;
		}
		if (!append) {
			ret = vfs_truncate(inode, 0);
			if (ret < 0) {
				printk("echo: %s: %s\n", outfile,
				       strerror((int)ret));
				return;
			}
		} else {
			write_pos = inode->size;
		}
		line[len++] = '\n';
		ret = vfs_write(inode, line, len, write_pos);
		if (ret != (ssize_t)len) {
			printk("echo: %s: %s\n", outfile,
			       strerror(ret < 0 ? (int)ret : -EIO));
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
	struct inode *target;
	int ret;

	if (argc < 2) {
		printk("usage: rm <file>\n");
		return;
	}

	target = vfs_lookup_path(argv[1], cwd);
	if (target && S_ISDIR(target->mode))
		ret = vfs_rmdir(cwd, argv[1]);
	else
		ret = vfs_unlink(cwd, argv[1]);
	if (ret < 0)
		printk("rm: %s: %s\n", argv[1], strerror(ret));
}

void cmd_rmdir(struct inode *cwd, int argc, char **argv)
{
	int ret;

	if (argc < 2) {
		printk("usage: rmdir <dir>\n");
		return;
	}
	ret = vfs_rmdir(cwd, argv[1]);
	if (ret < 0)
		printk("rmdir: %s: %s\n", argv[1], strerror(ret));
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
	printk("mode: %04o (%s)\n", inode->mode & 07777,
	       S_ISDIR(inode->mode) ? "directory" : "regular");
	printk("owner: %u:%u\n", inode->uid, inode->gid);
	printk("label: %s\n", inode->label);
	printk("size: %llu bytes\n", (unsigned long long)inode->size);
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

void cmd_chmod(struct inode *cwd, int argc, char **argv)
{
	struct inode *inode;
	u16 mode;
	int ret;

	if (argc < 3 || parse_octal_mode(argv[1], &mode) < 0) {
		printk("usage: chmod <octal-mode> <path>\n");
		return;
	}
	inode = vfs_lookup_path(argv[2], cwd);
	if (!inode) {
		printk("chmod: %s: no such file or permission denied\n", argv[2]);
		return;
	}
	ret = vfs_chmod(inode, mode);
	if (ret < 0)
		printk("chmod: %s: %s\n", argv[2], strerror(ret));
}

void cmd_chown(struct inode *cwd, int argc, char **argv)
{
	struct inode *inode;
	char owner_group[32];
	char *separator;
	u32 uid;
	u32 gid;
	int ret;

	if (argc < 3 || strlen(argv[1]) >= sizeof(owner_group)) {
		printk("usage: chown <uid[:gid]> <path>\n");
		return;
	}
	strcpy(owner_group, argv[1]);
	separator = strchr(owner_group, ':');
	if (separator)
		*separator++ = '\0';
	if (shell_parse_uint(owner_group, &uid) < 0) {
		printk("chown: invalid uid\n");
		return;
	}
	inode = vfs_lookup_path(argv[2], cwd);
	if (!inode) {
		printk("chown: %s: no such file or permission denied\n", argv[2]);
		return;
	}
	gid = inode->gid;
	if (separator && shell_parse_uint(separator, &gid) < 0) {
		printk("chown: invalid gid\n");
		return;
	}
	ret = vfs_chown(inode, uid, gid);
	if (ret < 0)
		printk("chown: %s: %s\n", argv[2], strerror(ret));
}

void cmd_id(void)
{
	struct security_cred *cred = security_current_cred();
	u32 i;

	if (!cred)
		return;
	printk("uid=%u gid=%u groups=", cred->uid, cred->gid);
	printk("%u", cred->gid);
	for (i = 0; i < cred->group_count; i++)
		printk(",%u", cred->groups[i]);
	printk(" domain=%s\n", cred->domain);
}

void cmd_umask(int argc, char **argv)
{
	struct task *task = task_current();
	u16 mask;
	size_t i;
	u32 value = 0;

	if (!task)
		return;
	if (argc == 1) {
		printk("%04o\n", task->umask);
		return;
	}
	if (strlen(argv[1]) > 4) {
		printk("umask: expected octal mode\n");
		return;
	}
	for (i = 0; argv[1][i]; i++) {
		if (argv[1][i] < '0' || argv[1][i] > '7') {
			printk("umask: expected octal mode\n");
			return;
		}
		value = value * 8 + (u32)(argv[1][i] - '0');
	}
	if (value > 0777) {
		printk("umask: mode out of range\n");
		return;
	}
	mask = (u16)value;
	task->umask = mask;
}

void cmd_label(struct inode *cwd, int argc, char **argv)
{
	struct inode *inode;
	int ret;

	if (argc < 2) {
		printk("usage: label <path> [type]\n");
		return;
	}
	inode = vfs_lookup_path(argv[1], cwd);
	if (!inode) {
		printk("label: %s: no such file or permission denied\n", argv[1]);
		return;
	}
	if (argc == 2) {
		printk("%s\n", inode->label);
		return;
	}
	ret = vfs_set_label(inode, argv[2]);
	if (ret < 0)
		printk("label: %s: %s\n", argv[1], strerror(ret));
}

void cmd_policy(struct inode *cwd, int argc, char **argv)
{
	static char policy_text[16384];
	static const char persistent_path[] = "/iron/cfg/ironos.policy";
	struct inode *inode;
	ssize_t n;
	size_t length = 0;
	int ret;

	if (argc == 2 && !strcmp(argv[1], "status")) {
		printk("policy: %s\n", security_policy_ready() ?
		       "enforcing" : "invalid (fail-closed)");
		return;
	}
	if (argc != 3 || strcmp(argv[1], "load")) {
		printk("usage: policy status | policy load <path>\n");
		return;
	}
	inode = vfs_lookup_path(argv[2], cwd);
	if (!inode || !S_ISREG(inode->mode)) {
		printk("policy: cannot read %s\n", argv[2]);
		return;
	}
	while (length < sizeof(policy_text)) {
		n = vfs_read(inode, policy_text + length,
			     sizeof(policy_text) - length, length);
		if (n < 0) {
			printk("policy: read failed: %s\n", strerror((int)n));
			return;
		}
		if (!n)
			break;
		length += (size_t)n;
	}
	if (length == sizeof(policy_text)) {
		printk("policy: file too large\n");
		return;
	}
	ret = security_load_policy(policy_text, length);
	if (ret < 0) {
		printk("policy: rejected\n");
	} else {
		struct inode *saved = vfs_lookup_path(persistent_path, cwd);

		if (!saved) {
			if (!vfs_lookup_path("/iron/cfg", cwd) &&
			    vfs_mkdir(cwd, "/iron/cfg") < 0) {
				printk("policy: loaded, but cannot create /iron/cfg\n");
				return;
			}
			saved = vfs_create_file(cwd, persistent_path);
		}
		if (!saved || vfs_write(saved, policy_text, length, 0) !=
		    (ssize_t)length || vfs_truncate(saved, length) < 0 ||
		    vfs_chmod(saved, 0600) < 0 ||
		    vfs_set_label(saved, "system_conf_t") < 0) {
			printk("policy: loaded, but persistence failed\n");
			return;
		}
		printk("policy: loaded\n");
	}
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
	if (security_inode_permission(target, MAY_EXEC) < 0) {
		printk("cd: %s: permission denied\n", argv[1]);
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
	struct inode *disk;
	struct inode *dir;
	struct inode *file;
	struct fatfs_scan scan;
	char text[] = "hello";
	char buf[16];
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
	if (vfs_mkdir(disk, "FSTEST/Long Folder Name") < 0)
		ret = -7;

	file = vfs_create_file(shell_cwd, "/disk/FSTEST/A.TXT");
	if (!file || vfs_write(file, text, 5, 0) != 5)
		ret = -3;
	if (vfs_unlink(shell_cwd, "/disk/FSTEST/A.TXT") < 0)
		ret = -4;

	file = vfs_create_file(shell_cwd, "/disk/FSTEST/R.TXT");
	if (!file || vfs_write(file, "rename", 6, 0) != 6)
		ret = -16;
	if (vfs_rename(shell_cwd, "/disk/FSTEST/R.TXT",
		       "/disk/FSTEST/Renamed File.txt") < 0)
		ret = -17;
	if (vfs_lookup_path("/disk/FSTEST/R.TXT", shell_cwd))
		ret = -18;
	file = vfs_lookup_path("/disk/FSTEST/Renamed File.txt", shell_cwd);
	if (!file) {
		ret = -19;
	} else {
		memset(buf, 0, sizeof(buf));
		if (vfs_read(file, buf, sizeof(buf), 0) != 6 ||
		    memcmp(buf, "rename", 6))
			ret = -19;
	}
	if (vfs_rename(shell_cwd, "/disk/FSTEST/Renamed File.txt",
		       "/disk/FSTEST/Long Folder Name/R2.TXT") < 0)
		ret = -20;
	if (!vfs_lookup_path("/disk/FSTEST/Long Folder Name/R2.TXT",
			     shell_cwd))
		ret = -21;
	if (vfs_rename(shell_cwd, "/disk/FSTEST/SUB",
		       "/disk/FSTEST/Long Folder Name/SUB2") < 0)
		ret = -22;
	if (!vfs_lookup_path("/disk/FSTEST/Long Folder Name/SUB2",
			     shell_cwd))
		ret = -23;
	if (vfs_lookup_path("/disk/FSTEST/SUB", shell_cwd))
		ret = -24;
	if (vfs_rename(shell_cwd, "/disk/FSTEST/Long Folder Name/SUB2",
		       "/disk/FSTEST/SUB") < 0)
		ret = -25;
	if (vfs_rename(shell_cwd, "/disk/FSTEST/Long Folder Name/R2.TXT",
		       "/disk/FSTEST/R2.TXT") < 0)
		ret = -26;
	if (vfs_unlink(shell_cwd, "/disk/FSTEST/R2.TXT") < 0)
		ret = -27;

	file = vfs_create_file(shell_cwd,
			       "/disk/FSTEST/Long Folder Name/Deep File.txt");
	if (!file || vfs_write(file, text, 5, 0) != 5)
		ret = -8;
	file = vfs_lookup_path("/disk/FSTEST/Long Folder Name/Deep File.txt",
			       shell_cwd);
	if (!file)
		ret = -9;
	else {
		struct inode *lower = vfs_lookup_path(
			"/disk/FSTEST/long folder name/DEEP FILE.TXT",
			shell_cwd);

		if (!lower || lower->ino != file->ino)
			ret = -9;
	}
	memset(buf, 0, sizeof(buf));
	if (!file || vfs_read(file, buf, sizeof(buf), 0) != 5 ||
	    memcmp(buf, text, 5))
		ret = -10;
	scan.want = "Deep File.txt";
	scan.found = 0;
	dir = vfs_lookup_path("/disk/FSTEST/Long Folder Name", shell_cwd);
	if (!dir)
		ret = -11;
	else
		vfs_readdir(dir, fatfs_scan_cb, &scan);
	if (!scan.found)
		ret = -12;
	if (vfs_unlink(shell_cwd,
		       "/disk/FSTEST/Long Folder Name/Deep File.txt") < 0)
		ret = -13;
	if (vfs_rmdir(shell_cwd, "/disk/FSTEST/Long Folder Name") < 0)
		ret = -14;
	if (vfs_lookup_path("/disk/FSTEST/Long Folder Name", shell_cwd))
		ret = -15;

	if (vfs_rmdir(shell_cwd, "/disk/FSTEST/SUB") < 0)
		ret = -5;
	if (vfs_rmdir(shell_cwd, "/disk/FSTEST") < 0)
		ret = -6;

	printk("fatfs: %s (mkdir/lfn/subdir/write/read/rename/unlink/rmdir)\n",
	       ret ? "FAIL" : "PASS");
	if (ret)
		printk("fatfs: failed step %d\n", -ret);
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


