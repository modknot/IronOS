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

#define IPKG_IO_SIZE 2048

struct ipkg_file {
	struct ipkg_record record;
	u64 offset;
	char path[NAME_MAX + 16];
};

struct ipkg_prefix {
	u8 magic[8];
	u32 version;
} __attribute__((packed));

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

static int read_exact(struct inode *source, void *buffer, size_t size,
		      u64 offset)
{
	u8 *out = buffer;
	size_t done = 0;

	while (done < size) {
		ssize_t n = vfs_read(source, out + done, size - done,
				     offset + done);

		if (n <= 0)
			return n < 0 ? (int)n : -EIO;
		done += (size_t)n;
	}
	return 0;
}

static int crc32_range(struct inode *source, u64 offset, u64 size, u32 *out)
{
	u8 buffer[IPKG_IO_SIZE];
	u32 crc = CRC32_INITIAL;

	while (size) {
		size_t count = size > sizeof(buffer) ?
			       sizeof(buffer) : (size_t)size;
		int ret = read_exact(source, buffer, count, offset);

		if (ret < 0)
			return ret;
		crc = crc32_update(crc, buffer, count);
		offset += count;
		size -= count;
	}
	*out = crc32_finish(crc);
	return 0;
}

static void rollback_files(struct ipkg_file *files, u64 count)
{
	u64 i;

	for (i = 0; i < count; i++) {
		if (vfs_unlink(ramfs_root(), files[i].path) < 0)
			printk("pkg: rollback could not remove %s\n",
			       files[i].path);
	}
}

static int read_package_record(struct inode *source, u32 version,
			       u64 record_offset, struct ipkg_record *out)
{
	if (version == IPKG_VERSION_LEGACY) {
		struct ipkg_record_v1 legacy;
		int ret = read_exact(source, &legacy, sizeof(legacy),
				     record_offset);

		if (ret < 0)
			return ret;
		out->kind = legacy.kind;
		out->reserved = 0;
		out->size = legacy.size;
		out->crc32 = legacy.crc32;
		memcpy(out->name, legacy.name, sizeof(out->name));
		return 0;
	}
	return read_exact(source, out, sizeof(*out), record_offset);
}

void cmd_ipkg_install(struct inode *cwd, const char *archive_path)
{
	static const u8 magic[8] = {
		'I', 'P', 'K', 'G', '\r', '\n', 0x1a, '\n'
	};
	struct ipkg_prefix prefix;
	struct ipkg_header header;
	struct ipkg_header_v1 legacy_header;
	struct ipkg_file *files = NULL;
	char package_name[64];
	char package_version[32];
	struct inode *source;
	u64 file_count;
	u64 payload_size;
	u64 header_size;
	u64 record_size;
	u64 payload_start;
	u64 pos = 0;
	u64 created = 0;
	u64 files_bytes;
	u64 i;
	size_t files_allocation;
	int need_bin = 0;
	int need_lib = 0;
	int ret = -EINVAL;

	if (security_current_cred()->uid != 0) {
		printk("pkg: install requires root\n");
		return;
	}
	source = vfs_lookup_path(archive_path, cwd);
	if (!source || !S_ISREG(source->mode) ||
	    source->size < sizeof(prefix)) {
		printk("pkg: archive is not a valid regular file\n");
		return;
	}
	ret = read_exact(source, &prefix, sizeof(prefix), 0);
	if (ret < 0 || memcmp(prefix.magic, magic, sizeof(magic)))
		goto fail;

	if (prefix.version == IPKG_VERSION) {
		ret = read_exact(source, &header, sizeof(header), 0);
		if (ret < 0 || header.header_size != sizeof(header))
			goto fail;
		file_count = header.file_count;
		payload_size = header.payload_size;
		header_size = sizeof(header);
		record_size = sizeof(struct ipkg_record);
		ret = field_copy(package_name, sizeof(package_name),
				 header.package_name,
				 sizeof(header.package_name));
		if (ret < 0)
			goto fail;
		ret = field_copy(package_version, sizeof(package_version),
				 header.package_version,
				 sizeof(header.package_version));
		if (ret < 0)
			goto fail;
	} else if (prefix.version == IPKG_VERSION_LEGACY) {
		ret = read_exact(source, &legacy_header, sizeof(legacy_header), 0);
		if (ret < 0)
			goto fail;
		file_count = legacy_header.file_count;
		payload_size = legacy_header.payload_size;
		header_size = sizeof(legacy_header);
		record_size = sizeof(struct ipkg_record_v1);
		ret = field_copy(package_name, sizeof(package_name),
				 legacy_header.package_name,
				 sizeof(legacy_header.package_name));
		if (ret < 0)
			goto fail;
		ret = field_copy(package_version, sizeof(package_version),
				 legacy_header.package_version,
				 sizeof(legacy_header.package_version));
		if (ret < 0)
			goto fail;
	} else {
		goto fail;
	}

	if (!file_count || !package_component_valid(package_name) ||
	    !package_component_valid(package_version) ||
	    file_count > (source->size - header_size) / (record_size + 1) ||
	    file_count > (u64)(~(size_t)0) / sizeof(*files))
		goto fail;
	if (file_count > (~(u64)0 - header_size) / record_size)
		goto fail;
	files_bytes = file_count * record_size;
	payload_start = header_size + files_bytes;
	if (payload_start > source->size ||
	    payload_size != source->size - payload_start)
		goto fail;

	files_allocation = (size_t)file_count * sizeof(*files);
	files = kzalloc(files_allocation);
	if (!files) {
		ret = -ENOMEM;
		goto fail;
	}

	for (i = 0; i < file_count; i++) {
		struct ipkg_record *record = &files[i].record;
		char name[sizeof(record->name)];
		const char *directory;
		u64 next;
		u32 checksum;

		ret = read_package_record(source, prefix.version,
					  header_size + i * record_size,
					  record);
		if (ret < 0)
			goto fail;
		if ((prefix.version == IPKG_VERSION && record->reserved) ||
		    field_copy(name, sizeof(name), record->name,
			       sizeof(record->name)) < 0 ||
		    !package_component_valid(name) || !record->size ||
		    (record->kind != IPKG_FILE_BIN &&
		     record->kind != IPKG_FILE_LIB))
			goto fail;
		if (record->size > (~(u64)0 - pos))
			goto fail;
		next = pos + record->size;
		if (next > payload_size)
			goto fail;
		files[i].offset = pos;
		ret = crc32_range(source, payload_start + pos,
				  record->size, &checksum);
		if (ret < 0 || checksum != record->crc32) {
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
	if (pos != payload_size)
		goto fail;
	if (need_bin && (ret = package_dir("/posix/bin")) < 0)
		goto fail;
	if (need_lib && (ret = package_dir("/posix/lib")) < 0)
		goto fail;

	for (i = 0; i < file_count; i++) {
		struct inode *dest;
		u32 mode = files[i].record.kind == IPKG_FILE_BIN ?
			   0755 : 0644;
		u64 copied = 0;
		u32 crc = CRC32_INITIAL;
		u8 buffer[IPKG_IO_SIZE];

		dest = vfs_create_file(ramfs_root(), files[i].path);
		if (!dest) {
			ret = -EIO;
			goto rollback;
		}
		created++;
		while (copied < files[i].record.size) {
			size_t count = files[i].record.size - copied >
				       sizeof(buffer) ? sizeof(buffer) :
				       (size_t)(files[i].record.size - copied);

			ret = read_exact(source, buffer, count,
					 payload_start + files[i].offset + copied);
			if (ret < 0)
				goto rollback;
			crc = crc32_update(crc, buffer, count);
			if (vfs_write(dest, buffer, count, copied) !=
			    (ssize_t)count) {
				ret = -EIO;
				goto rollback;
			}
			copied += count;
		}
		if (crc32_finish(crc) != files[i].record.crc32 ||
		    vfs_chmod(dest, mode) < 0 ||
		    vfs_set_label(dest, "public_content_t") < 0) {
			ret = -EIO;
			goto rollback;
		}
	}

	printk("installed package %s %s (%llu files)\n", package_name,
	       package_version, (unsigned long long)file_count);
	kfree(files);
	return;

rollback:
	rollback_files(files, created);
fail:
	printk("pkg: invalid or failed archive %s (%d)\n", archive_path, ret);
	kfree(files);
}
