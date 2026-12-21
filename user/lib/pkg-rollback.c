/* SPDX-License-Identifier: GPL-2.0 */
#include <ironos/io/io.h>
#include <ironos/io/errno.h>
#include <ironos/io/fs.h>
#include <ironos/io/memory.h>
#include <ironos/io/pkgdb.h>
#include <ironos/io/print.h>
#include <ironos/io/string.h>

#define ROLLBACK_MAGIC "IPBACK01"
#define ROLLBACK_BUF 1024

struct rb_header {
	char magic[8];
	u32 file_count;
	u32 dep_count;
	char version[PKGDB_VERSION_MAX];
	u32 reserved;
} __attribute__((packed));

static void rollback_path(const char *name, char *out, size_t size)
{
	snprintf(out, size, "/iron/cfg/rollback-%s.bin", name);
}

static int write_all(struct io_node *inode, const void *data, size_t size,
		     u64 *pos)
{
	ssize_t ret = io_fs_write_at(inode, data, size, *pos);

	if (ret != (ssize_t)size)
		return ret < 0 ? (int)ret : -EIO;
	*pos += size;
	return 0;
}

static int read_all(struct io_node *inode, void *data, size_t size, u64 *pos)
{
	ssize_t ret = io_fs_read_at(inode, data, size, *pos);

	if (ret != (ssize_t)size)
		return ret < 0 ? (int)ret : -EIO;
	*pos += size;
	return 0;
}

int pkg_rollback_save(const struct pkgdb_package *package)
{
	char path[IO_PATH_MAX];
	char src_path[IO_PATH_MAX];
	struct io_node *out;
	struct io_node *src;
	struct rb_header header;
	u64 pos = 0;
	u64 i;
	int ret;

	if (!package || !package->name[0])
		return -EINVAL;
	rollback_path(package->name, path, sizeof(path));
	out = io_fs_lookup(path, io_fs_root());
	if (!out)
		out = io_fs_create_file(io_fs_root(), path);
	if (!out)
		return -EIO;
	if (io_fs_truncate(out, 0) < 0)
		return -EIO;
	memset(&header, 0, sizeof(header));
	memcpy(header.magic, ROLLBACK_MAGIC, 8);
	header.file_count = (u32)package->file_count;
	header.dep_count = (u32)package->dependency_count;
	strncpy(header.version, package->version, sizeof(header.version) - 1);
	ret = write_all(out, &header, sizeof(header), &pos);
	if (ret < 0)
		goto fail;
	for (i = 0; i < package->file_count; i++) {
		struct pkgdb_file record;
		u8 buffer[ROLLBACK_BUF];
		u64 copied = 0;

		snprintf(src_path, sizeof(src_path), "%s%s",
			 package->files[i].kind == 1 ? "/iron/apps/" : "/iron/libs/",
			 package->files[i].name);
		src = io_fs_lookup(src_path, io_fs_root());
		if (!src || !IO_IS_FILE(src->mode)) {
			ret = -ENOENT;
			goto fail;
		}
		record = package->files[i];
		ret = write_all(out, &record, sizeof(record), &pos);
		if (ret < 0)
			goto fail;
		ret = write_all(out, &src->size, sizeof(src->size), &pos);
		if (ret < 0)
			goto fail;
		while (copied < src->size) {
			size_t chunk = src->size - copied > sizeof(buffer) ?
				       sizeof(buffer) : (size_t)(src->size - copied);
			ssize_t n = io_fs_read_at(src, buffer, chunk, copied);

			if (n != (ssize_t)chunk) {
				ret = n < 0 ? (int)n : -EIO;
				goto fail;
			}
			ret = write_all(out, buffer, chunk, &pos);
			if (ret < 0)
				goto fail;
			copied += chunk;
		}
	}
	for (i = 0; i < package->dependency_count; i++) {
		ret = write_all(out, &package->dependencies[i],
				sizeof(package->dependencies[i]), &pos);
		if (ret < 0)
			goto fail;
	}
	return 0;
fail:
	(void)io_fs_truncate(out, 0);
	return ret;
}

int pkg_rollback_restore(const char *name)
{
	char path[IO_PATH_MAX];
	char target[IO_PATH_MAX];
	struct io_node *in;
	struct io_node *dest;
	struct rb_header header;
	struct pkgdb_package record;
	struct pkgdb db;
	u64 pos = 0;
	u64 i;
	int ret;

	if (!name || !name[0])
		return -EINVAL;
	if (io_auth_cred()->uid != 0)
		return -EPERM;
	rollback_path(name, path, sizeof(path));
	in = io_fs_lookup(path, io_fs_root());
	if (!in || !IO_IS_FILE(in->mode))
		return -ENOENT;
	ret = read_all(in, &header, sizeof(header), &pos);
	if (ret < 0)
		return ret;
	if (memcmp(header.magic, ROLLBACK_MAGIC, 8) ||
	    header.file_count > 64 || header.dep_count > 32)
		return -EINVAL;
	memset(&record, 0, sizeof(record));
	memset(&db, 0, sizeof(db));
	strncpy(record.name, name, PKGDB_NAME_MAX - 1);
	strncpy(record.version, header.version, PKGDB_VERSION_MAX - 1);
	record.file_count = header.file_count;
	record.dependency_count = header.dep_count;
	record.files = io_mem_zalloc(sizeof(*record.files) * (header.file_count ? header.file_count : 1));
	record.dependencies = io_mem_zalloc(sizeof(*record.dependencies) * (header.dep_count ? header.dep_count : 1));
	if (!record.files || !record.dependencies) {
		ret = -ENOMEM;
		goto out;
	}
	for (i = 0; i < header.file_count; i++) {
		u64 size;
		u8 buffer[ROLLBACK_BUF];
		u64 copied = 0;

		ret = read_all(in, &record.files[i], sizeof(record.files[i]), &pos);
		if (ret < 0)
			goto out;
		ret = read_all(in, &size, sizeof(size), &pos);
		if (ret < 0)
			goto out;
		snprintf(target, sizeof(target), "%s%s",
			 record.files[i].kind == 1 ? "/iron/apps/" : "/iron/libs/",
			 record.files[i].name);
		dest = io_fs_lookup(target, io_fs_root());
		if (!dest)
			dest = io_fs_create_file(io_fs_root(), target);
		if (!dest) {
			ret = -EIO;
			goto out;
		}
		if (io_fs_truncate(dest, 0) < 0) {
			ret = -EIO;
			goto out;
		}
		while (copied < size) {
			size_t chunk = size - copied > sizeof(buffer) ?
				       sizeof(buffer) : (size_t)(size - copied);

			ret = read_all(in, buffer, chunk, &pos);
			if (ret < 0)
				goto out;
			if (io_fs_write_at(dest, buffer, chunk, copied) != (ssize_t)chunk) {
				ret = -EIO;
				goto out;
			}
			copied += chunk;
		}
		(void)io_fs_chmod(dest, record.files[i].kind == 1 ? 0755 : 0644);
		(void)io_fs_set_label(dest, "public_content_t");
	}
	for (i = 0; i < header.dep_count; i++) {
		ret = read_all(in, &record.dependencies[i],
			       sizeof(record.dependencies[i]), &pos);
		if (ret < 0)
			goto out;
	}
	ret = pkgdb_load(&db);
	if (ret < 0)
		goto out;
	{
		struct pkgdb_package *current = pkgdb_find(&db, name);
		u64 j;

		if (current) {
			for (j = 0; j < current->file_count; j++) {
				u64 k;
				int keep = 0;

				for (k = 0; k < record.file_count; k++)
					if (current->files[j].kind == record.files[k].kind &&
					    !strcmp(current->files[j].name,
						    record.files[k].name)) {
						keep = 1;
						break;
					}
				if (!keep) {
					snprintf(target, sizeof(target), "%s%s",
						 current->files[j].kind == 1 ?
						 "/iron/apps/" : "/iron/libs/",
						 current->files[j].name);
					(void)io_fs_unlink(io_fs_root(), target);
				}
			}
		}
	}
	pkgdb_remove(&db, name);
	ret = pkgdb_add(&db, &record);
	if (ret == 0)
		ret = pkgdb_save(&db);
	pkgdb_free(&db);
	if (ret == 0)
		(void)io_fs_unlink(io_fs_root(), path);
out:
	io_mem_free(record.files);
	io_mem_free(record.dependencies);
	return ret;
}
