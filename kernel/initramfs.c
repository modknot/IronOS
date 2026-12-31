/* SPDX-License-Identifier: GPL-2.0 */
#include <kernel/errno.h>
#include <kernel/fs.h>
#include <kernel/initramfs.h>
#include <kernel/printk.h>
#include <kernel/security.h>
#include <kernel/string.h>

extern const u8 initramfs_init_start[], initramfs_init_end[];
extern const u8 initramfs_sh_start[], initramfs_sh_end[];
extern const u8 initramfs_desktop_start[], initramfs_desktop_end[];
extern const u8 initramfs_edit_start[], initramfs_edit_end[];
extern const u8 initramfs_files_start[], initramfs_files_end[];
extern const u8 initramfs_procs_start[], initramfs_procs_end[];
extern const u8 initramfs_vnc_start[], initramfs_vnc_end[];

struct initramfs_file {
	const char *path;
	const u8 *start;
	const u8 *end;
};

static int seed_one(const struct initramfs_file *file)
{
	struct inode *inode;
	size_t size = (size_t)(file->end - file->start);

	inode = vfs_lookup_path(file->path, ramfs_root());
	if (!inode)
		inode = vfs_create_file(ramfs_root(), file->path);
	if (!inode || !S_ISREG(inode->mode))
		return -EIO;
	if (vfs_write(inode, file->start, size, 0) != (ssize_t)size)
		return -EIO;
	if (vfs_truncate(inode, size) < 0 || vfs_chmod(inode, 0755) < 0 ||
	    vfs_chown(inode, 0, 0) < 0 ||
	    vfs_set_label(inode, "public_content_t") < 0)
		return -EIO;
	return 0;
}

int initramfs_seed(void)
{
	static const struct initramfs_file files[] = {
		{ "/bin/init.apc", initramfs_init_start, initramfs_init_end },
		{ "/bin/sh.apc", initramfs_sh_start, initramfs_sh_end },
		{ "/bin/desktop.apc", initramfs_desktop_start,
		  initramfs_desktop_end },
		{ "/bin/edit.apc", initramfs_edit_start, initramfs_edit_end },
		{ "/bin/files.apc", initramfs_files_start, initramfs_files_end },
		{ "/bin/procs.apc", initramfs_procs_start, initramfs_procs_end },
		{ "/bin/vnc.apc", initramfs_vnc_start, initramfs_vnc_end },
	};
	size_t i;

	if (!vfs_lookup_path("/bin", ramfs_root()) &&
	    vfs_mkdir(ramfs_root(), "/bin") < 0)
		return -EIO;
	for (i = 0; i < ARRAY_SIZE(files); i++) {
		int ret = seed_one(&files[i]);

		if (ret < 0) {
			printk("initramfs: %s failed (%d)\n", files[i].path, ret);
			return ret;
		}
		printk("initramfs: %s %u bytes\n", files[i].path,
		       (unsigned int)(files[i].end - files[i].start));
	}
	return 0;
}
