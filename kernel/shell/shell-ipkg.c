/* SPDX-License-Identifier: GPL-2.0 */
#include <kernel/crc32.h>
#include <kernel/errno.h>
#include <kernel/fs.h>
#include <kernel/ipkg.h>
#include <kernel/mm.h>
#include <kernel/printk.h>
#include <kernel/security.h>
#include <kernel/string.h>

#include "shell.h"

struct ipkg_file {
	struct ipkg_record record;
	u32 offset;
	char path[PATH_MAX];
};

static int field_copy(char *out, size_t out_size,
		      const char *input, size_t input_size)
{
	size_t length;

	for (length = 0; length < input_size && input[length]; length++)
		;
	if (!length || length == input_size || length >= out_size)
		return -EINVAL;
	memcpy(out, input, length);
	out[length] = '\0';
	return 0;
}

static int package_component_valid(const char *name)
{
	size_t i;
	size_t length = strlen(name);

	if (!length || length > NAME_MAX || !strcmp(name, ".") ||
	    !strcmp(name, ".."))
		return 0;
	for (i = 0; i < length; i++) {
		char c = name[i];

		if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
		      (c >= '0' && c <= '9') || c == '.' || c == '_' ||
		      c == '-' || c == '+'))
			return 0;
	}
	return 1;
}

static int package_dir(const char *path)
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

static void rollback_files(struct ipkg_file *files, u32 count)
{
	u32 i;

	for (i = 0; i < count; i++) {
		if (vfs_unlink(ramfs_root(), files[i].path) < 0)
			printk("pkg: rollback could not remove %s\n",
			       files[i].path);
	}
}

void cmd_ipkg_install(struct inode *cwd, const char *archive_path)
{
	static const u8 magic[8] = { 'I', 'P', 'K', 'G', '\r', '\n', 0x1a, '\n' };
	struct ipkg_header header;
	struct ipkg_file *files;
	char package_name[sizeof(header.package_name)];
	char package_version[sizeof(header.package_version)];
	struct inode *source;
	u8 *archive = NULL;
	u64 pos = 0;
	u64 payload_start;
	u32 created = 0;
	u32 i;
	int need_bin = 0;
	int need_lib = 0;
	int ret = -EINVAL;

	if (security_current_cred()->uid != 0) {
		printk("pkg: install requires root\n");
		return;
	}
	source = vfs_lookup_path(archive_path, cwd);
	if (!source || !S_ISREG(source->mode)) {
		printk("pkg: archive is not a regular file\n");
		return;
	}
	if (source->size < sizeof(header) ||
	    source->size > IPKG_PACKAGE_MAX) {
		printk("pkg: archive size is outside the supported range\n");
		return;
	}
	files = kzalloc(sizeof(*files) * IPKG_FILE_MAX);
	if (!files) {
		printk("pkg: out of memory\n");
		return;
	}
	archive = kmalloc((size_t)source->size);
	if (!archive) {
		printk("pkg: out of memory\n");
		kfree(files);
		return;
	}
	while (pos < source->size) {
		size_t count = (size_t)(source->size - pos);
		ssize_t n;

		if (count > 2048)
			count = 2048;
		n = vfs_read(source, archive + pos, count, pos);
		if (n <= 0) {
			ret = n < 0 ? (int)n : -EIO;
			goto fail;
		}
		pos += (u64)n;
	}
	memcpy(&header, archive, sizeof(header));
	if (memcmp(header.magic, magic, sizeof(magic)) ||
	    header.version != IPKG_VERSION ||
	    !header.file_count || header.file_count > IPKG_FILE_MAX ||
	    field_copy(package_name, sizeof(package_name),
		       header.package_name, sizeof(header.package_name)) < 0 ||
	    field_copy(package_version, sizeof(package_version),
		       header.package_version,
		       sizeof(header.package_version)) < 0 ||
	    !package_component_valid(package_name) ||
	    !package_component_valid(package_version))
		goto fail;

	payload_start = sizeof(header) +
			(u64)header.file_count * sizeof(struct ipkg_record);
	if (payload_start > source->size ||
	    header.payload_size != source->size - payload_start)
		goto fail;

	pos = 0;
	for (i = 0; i < header.file_count; i++) {
		struct ipkg_record *record = &files[i].record;
		char name[sizeof(record->name)];
		const char *directory;
		u64 next;
		u32 j;

		memcpy(record, archive + sizeof(header) +
		       (u64)i * sizeof(*record), sizeof(*record));
		if (field_copy(name, sizeof(name), record->name,
			       sizeof(record->name)) < 0 ||
		    !package_component_valid(name) || !record->size ||
		    record->size > IPKG_PACKAGE_MAX ||
		    (record->kind != IPKG_FILE_BIN &&
		     record->kind != IPKG_FILE_LIB))
			goto fail;
		for (j = 0; j < i; j++) {
			if (files[j].record.kind == record->kind &&
			    !strcmp(files[j].record.name, record->name))
				goto fail;
		}
		next = pos + record->size;
		if (next < pos || next > header.payload_size)
			goto fail;
		files[i].offset = (u32)pos;
		if (crc32_buf(archive + payload_start + pos,
			      record->size) != record->crc32) {
			ret = -EIO;
			goto fail;
		}
		directory = record->kind == IPKG_FILE_BIN ?
			    "/posix/bin" : "/posix/lib";
		if (record->kind == IPKG_FILE_BIN)
			need_bin = 1;
		else
			need_lib = 1;
		snprintf(files[i].path, sizeof(files[i].path), "%s/%s",
			 directory, name);
		if (vfs_lookup_path(files[i].path, ramfs_root())) {
			ret = -EEXIST;
			goto fail;
		}
		pos = next;
	}
	if (pos != header.payload_size)
		goto fail;
	if (need_bin && (ret = package_dir("/posix/bin")) < 0)
		goto fail;
	if (need_lib && (ret = package_dir("/posix/lib")) < 0)
		goto fail;

	for (i = 0; i < header.file_count; i++) {
		struct inode *dest;
		u32 mode = files[i].record.kind == IPKG_FILE_BIN ?
			   0755 : 0644;
		ssize_t written;

		dest = vfs_create_file(ramfs_root(), files[i].path);
		if (!dest) {
			ret = -EIO;
			goto rollback;
		}
		created++;
		written = vfs_write(dest, archive + payload_start +
				    files[i].offset,
				    files[i].record.size, 0);
		if (written != (ssize_t)files[i].record.size ||
		    vfs_chmod(dest, mode) < 0 ||
		    vfs_set_label(dest, "public_content_t") < 0) {
			ret = -EIO;
			goto rollback;
		}
	}

	printk("installed package %s %s (%u files)\n", package_name,
	       package_version, header.file_count);
	kfree(archive);
	kfree(files);
	return;

rollback:
	rollback_files(files, created);
fail:
	printk("pkg: invalid or failed archive %s (%d)\n", archive_path, ret);
	kfree(archive);
	kfree(files);
}
