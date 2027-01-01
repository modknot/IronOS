/* SPDX-License-Identifier: GPL-2.0 */
#include <ironos/io/crypto.h>
#include <ironos/io/errno.h>
#include <ironos/io/fs.h>
#include <ironos/io/mexi.h>
#include <ironos/io/memory.h>
#include <ironos/io/pkgdb.h>
#include <ironos/io/print.h>
#include <ironos/io/auth.h>
#include <ironos/io/string.h>

#include "shell.h"

#define MEXI_IO_SIZE 2048
#define MEXI_BACKUP_PREFIX "/iron/work/.mexi-backup-"

struct mexi_file {
	struct mexi_record record;
	u64 offset;
	char path[IO_PATH_MAX];
	char backup[IO_PATH_MAX];
	int existed;
	int written;
};

struct mexi_package {
	char name[64];
	char version[32];
	struct mexi_dependency *dependencies;
	u64 dependency_count;
	struct mexi_file *files;
	u64 file_count;
	u64 payload_start;
	u64 payload_size;
};

struct mexi_prefix {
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

	if (!length || length > IO_NAME_MAX || !strcmp(name, ".") ||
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

static int script_suffix(const char *name)
{
	static const char *const suffixes[] = {
		".sh", ".bat", ".cmd", ".ps1", ".py", ".js", ".pl", ".rb",
	};
	size_t length = strlen(name);
	size_t i;

	for (i = 0; i < sizeof(suffixes) / sizeof(suffixes[0]); i++) {
		size_t suffix_length = strlen(suffixes[i]);

		if (length > suffix_length &&
		    !strcmp(name + length - suffix_length, suffixes[i]))
			return 1;
	}
	return 0;
}

static int read_exact(struct io_node *source, void *buffer, size_t size,
		      u64 offset)
{
	u8 *out = buffer;
	size_t done = 0;

	while (done < size) {
		ssize_t n = io_fs_read_at(source, out + done, size - done,
				     offset + done);

		if (n <= 0)
			return n < 0 ? (int)n : -EIO;
		done += (size_t)n;
	}
	return 0;
}

static int crc32_range(struct io_node *source, u64 offset, u64 size, u32 *out)
{
	u8 buffer[MEXI_IO_SIZE];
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

static int read_package_record(struct io_node *source, u32 version,
			       u64 record_offset, struct mexi_record *out)
{
	if (version == MEXI_VERSION_LEGACY) {
		struct mexi_record_v1 legacy;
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
	if (version == MEXI_VERSION_V2) {
		struct mexi_record_v2 legacy;
		int ret = read_exact(source, &legacy, sizeof(legacy),
				     record_offset);

		if (ret < 0)
			return ret;
		out->kind = legacy.kind;
		out->reserved = legacy.reserved;
		out->size = legacy.size;
		out->crc32 = legacy.crc32;
		memcpy(out->name, legacy.name, sizeof(out->name));
		return 0;
	}
	return read_exact(source, out, sizeof(*out), record_offset);
}

static int package_owned_by(const struct pkgdb *db, const char *path,
			    const char *package_name)
{
	u64 i;
	u64 j;

	for (i = 0; i < db->count; i++) {
		const struct pkgdb_package *package = &db->packages[i];

		if (!strcmp(package->name, package_name))
			continue;
		for (j = 0; j < package->file_count; j++) {
			const char *name = package->files[j].name;
			const char *directory =
				package->files[j].kind == MEXI_FILE_APP ?
				"/iron/apps/" : "/iron/libs/";
			char owned[IO_PATH_MAX];

			snprintf(owned, sizeof(owned), "%s%s", directory, name);
			if (!strcmp(owned, path))
				return 1;
		}
	}
	return 0;
}

static int dependencies_satisfied(const struct pkgdb *db,
				  const struct mexi_package *package)
{
	u64 i;

	for (i = 0; i < package->dependency_count; i++) {
		const struct pkgdb_package *dependency =
			pkgdb_find((struct pkgdb *)db,
				   package->dependencies[i].name);

		if (!dependency ||
		    strcmp(dependency->version,
			   package->dependencies[i].version))
			return 0;
	}
	return 1;
}

static int copy_file(struct io_node *source, u64 source_pos,
		     struct io_node *dest, u64 dest_pos, u64 size)
{
	u8 buffer[MEXI_IO_SIZE];

	while (size) {
		size_t count = size > sizeof(buffer) ?
			       sizeof(buffer) : (size_t)size;
		int ret = read_exact(source, buffer, count, source_pos);

		if (ret < 0)
			return ret;
		if (io_fs_write_at(dest, buffer, count, dest_pos) !=
		    (ssize_t)count)
			return -EIO;
		source_pos += count;
		dest_pos += count;
		size -= count;
	}
	return 0;
}

static int backup_file(struct mexi_file *file, u64 index)
{
	struct io_node *source = io_fs_lookup(file->path, io_fs_root());
	struct io_node *dest;
	int ret;

	snprintf(file->backup, sizeof(file->backup), "%s%llu",
		 MEXI_BACKUP_PREFIX, (unsigned long long)index);
	dest = io_fs_lookup(file->backup, io_fs_root());
	if (dest)
		return -EEXIST;
	dest = io_fs_create_file(io_fs_root(), file->backup);
	if (!dest)
		return -EIO;
	ret = copy_file(source, 0, dest, 0, source->size);
	if (ret < 0) {
		(void)io_fs_unlink(io_fs_root(), file->backup);
		return ret;
	}
	return io_fs_chmod(dest, source->mode & 07777);
}

static int restore_file(struct mexi_file *file)
{
	struct io_node *backup = io_fs_lookup(file->backup, io_fs_root());
	struct io_node *target;
	int ret;

	if (!file->written)
		return 0;
	if (!backup)
		return -ENOENT;
	target = io_fs_lookup(file->path, io_fs_root());
	if (!target)
		target = io_fs_create_file(io_fs_root(), file->path);
	if (!target)
		return -EIO;
	ret = io_fs_truncate(target, 0);
	if (ret < 0)
		return ret;
	ret = copy_file(backup, 0, target, 0, backup->size);
	if (ret < 0)
		return ret;
	return io_fs_chmod(target, backup->mode & 07777);
}

static void remove_backups(struct mexi_file *files, u64 count)
{
	u64 i;

	for (i = 0; i < count; i++) {
		if (files[i].backup[0])
			(void)io_fs_unlink(io_fs_root(), files[i].backup);
	}
}

static int parse_archive(struct io_node *source, struct mexi_package *package)
{
	static const u8 magic[8] = {
		'M', 'E', 'X', 'I', '\r', '\n', 0x1a, '\n'
	};
	struct mexi_prefix prefix;
	struct mexi_header header;
	struct mexi_header_v2 header_v2;
	struct mexi_header_v1 header_v1;
	u64 header_size;
	u64 record_size;
	u64 dependency_size;
	u64 metadata_size;
	u64 pos;
	u64 i;
	int ret;

	memset(package, 0, sizeof(*package));
	ret = read_exact(source, &prefix, sizeof(prefix), 0);
	if (ret < 0 || memcmp(prefix.magic, magic, sizeof(magic)))
		return -EINVAL;

	if (prefix.version == MEXI_VERSION) {
		ret = read_exact(source, &header, sizeof(header), 0);
		if (ret < 0 || header.header_size != sizeof(header))
			return -EINVAL;
		header_size = sizeof(header);
		record_size = sizeof(struct mexi_record);
		dependency_size = sizeof(struct mexi_dependency);
		package->dependency_count = header.dependency_count;
		package->file_count = header.file_count;
		package->payload_size = header.payload_size;
		ret = field_copy(package->name, sizeof(package->name),
				 header.package_name,
				 sizeof(header.package_name));
		if (ret < 0)
			return ret;
		ret = field_copy(package->version, sizeof(package->version),
				 header.package_version,
				 sizeof(header.package_version));
		if (ret < 0)
			return ret;
	} else if (prefix.version == MEXI_VERSION_V2) {
		ret = read_exact(source, &header_v2, sizeof(header_v2), 0);
		if (ret < 0 || header_v2.header_size != sizeof(header_v2))
			return -EINVAL;
		header_size = sizeof(header_v2);
		record_size = sizeof(struct mexi_record_v2);
		dependency_size = 0;
		package->dependency_count = 0;
		package->file_count = header_v2.file_count;
		package->payload_size = header_v2.payload_size;
		ret = field_copy(package->name, sizeof(package->name),
				 header_v2.package_name,
				 sizeof(header_v2.package_name));
		if (ret < 0)
			return ret;
		ret = field_copy(package->version, sizeof(package->version),
				 header_v2.package_version,
				 sizeof(header_v2.package_version));
		if (ret < 0)
			return ret;
	} else if (prefix.version == MEXI_VERSION_LEGACY) {
		ret = read_exact(source, &header_v1, sizeof(header_v1), 0);
		if (ret < 0)
			return -EINVAL;
		header_size = sizeof(header_v1);
		record_size = sizeof(struct mexi_record_v1);
		dependency_size = 0;
		package->dependency_count = 0;
		package->file_count = header_v1.file_count;
		package->payload_size = header_v1.payload_size;
		ret = field_copy(package->name, sizeof(package->name),
				 header_v1.package_name,
				 sizeof(header_v1.package_name));
		if (ret < 0)
			return ret;
		ret = field_copy(package->version, sizeof(package->version),
				 header_v1.package_version,
				 sizeof(header_v1.package_version));
		if (ret < 0)
			return ret;
	} else {
		return -ENOTSUP;
	}

	if (!package->file_count ||
	    !package_component_valid(package->name) ||
	    !package_component_valid(package->version) ||
	    package->file_count >
	    (u64)(~(size_t)0) / sizeof(*package->files) ||
	    package->dependency_count >
	    (u64)(~(size_t)0) / sizeof(*package->dependencies))
		return -EINVAL;
	if (package->file_count > (~(u64)0 - header_size) / record_size ||
	    package->dependency_count >
	    (~(u64)0 - header_size - package->file_count * record_size) /
	    (dependency_size ? dependency_size : 1))
		return -EFBIG;
	metadata_size = package->file_count * record_size +
			package->dependency_count * dependency_size;
	package->payload_start = header_size + metadata_size;
	if (package->payload_start > source->size ||
	    package->payload_size != source->size - package->payload_start)
		return -EINVAL;
	package->files = io_mem_zalloc((size_t)package->file_count *
				 sizeof(*package->files));
	if (!package->files)
		return -ENOMEM;
	if (package->dependency_count) {
		package->dependencies =
			io_mem_zalloc((size_t)package->dependency_count *
				sizeof(*package->dependencies));
		if (!package->dependencies) {
			io_mem_free(package->files);
			return -ENOMEM;
		}
	}

	pos = 0;
	for (i = 0; i < package->file_count; i++) {
		struct mexi_file *file = &package->files[i];
		char name[sizeof(file->record.name)];
		const char *directory;
		u64 next;
		u32 checksum;

		ret = read_package_record(source, prefix.version,
					  header_size + i * record_size,
					  &file->record);
		if (ret < 0)
			goto fail;
		if ((prefix.version == MEXI_VERSION &&
		     file->record.reserved) ||
		    field_copy(name, sizeof(name), file->record.name,
			       sizeof(file->record.name)) < 0 ||
		    !package_component_valid(name) || script_suffix(name) ||
		    !file->record.size ||
		    (file->record.kind != MEXI_FILE_APP &&
		     file->record.kind != MEXI_FILE_LIB))
			goto invalid;
		if (file->record.size > (~(u64)0 - pos))
			goto invalid;
		next = pos + file->record.size;
		if (next > package->payload_size)
			goto invalid;
		file->offset = pos;
		ret = crc32_range(source, package->payload_start + pos,
				  file->record.size, &checksum);
		if (ret < 0 || checksum != file->record.crc32) {
			ret = -EIO;
			goto fail;
		}
		directory = file->record.kind == MEXI_FILE_APP ?
			    "/iron/apps/" : "/iron/libs/";
		snprintf(file->path, sizeof(file->path), "%s%s",
			 directory, name);
		{
			u64 j;

			for (j = 0; j < i; j++) {
				if (!strcmp(package->files[j].path, file->path))
					goto invalid;
			}
		}
		pos = next;
	}
	if (pos != package->payload_size)
		goto invalid;
	for (i = 0; i < package->dependency_count; i++) {
		struct mexi_dependency *dependency =
			&package->dependencies[i];
		u64 dependency_offset =
			header_size + package->file_count * record_size +
			i * dependency_size;

		ret = read_exact(source, dependency, sizeof(*dependency),
				 dependency_offset);
		if (ret < 0)
			goto fail;
		if (field_copy(dependency->name, sizeof(dependency->name),
			       dependency->name, sizeof(dependency->name)) < 0 ||
		    field_copy(dependency->version,
			       sizeof(dependency->version),
			       dependency->version,
			       sizeof(dependency->version)) < 0 ||
		    !package_component_valid(dependency->name) ||
		    !package_component_valid(dependency->version))
			goto invalid;
	}
	return 0;

invalid:
	ret = -EINVAL;
fail:
	io_mem_free(package->files);
	io_mem_free(package->dependencies);
	memset(package, 0, sizeof(*package));
	return ret;
}

static int version_compare(const char *a, const char *b)
{
	const char *pa = a;
	const char *pb = b;

	while (*pa || *pb) {
		u64 va = 0;
		u64 vb = 0;

		while (*pa >= '0' && *pa <= '9')
			va = va * 10 + (u64)(*pa++ - '0');
		while (*pb >= '0' && *pb <= '9')
			vb = vb * 10 + (u64)(*pb++ - '0');
		if (va < vb)
			return -1;
		if (va > vb)
			return 1;
		if (*pa == '.')
			pa++;
		if (*pb == '.')
			pb++;
		if (*pa && *pa != '.' && (*pa < '0' || *pa > '9'))
			return strcmp(pa, pb);
		if (*pb && *pb != '.' && (*pb < '0' || *pb > '9'))
			return strcmp(pa, pb);
	}
	return 0;
}

static int package_db_from_archive(const struct mexi_package *package,
				   struct pkgdb_package *record)
{
	u64 i;

	memset(record, 0, sizeof(*record));
	strcpy(record->name, package->name);
	strcpy(record->version, package->version);
	record->file_count = package->file_count;
	record->dependency_count = package->dependency_count;
	record->files = io_mem_alloc((size_t)record->file_count *
				sizeof(*record->files));
	if (!record->files)
		return -ENOMEM;
	for (i = 0; i < record->file_count; i++) {
		record->files[i].kind = package->files[i].record.kind;
		strcpy(record->files[i].name,
		       package->files[i].record.name);
	}
	if (record->dependency_count) {
		record->dependencies =
			io_mem_alloc((size_t)record->dependency_count *
				sizeof(*record->dependencies));
		if (!record->dependencies) {
			io_mem_free(record->files);
			return -ENOMEM;
		}
	}
	for (i = 0; i < record->dependency_count; i++) {
		strcpy(record->dependencies[i].name,
		       package->dependencies[i].name);
		strcpy(record->dependencies[i].version,
		       package->dependencies[i].version);
	}
	return 0;
}

static int rollback_install(struct mexi_package *package,
			    struct pkgdb *db, struct pkgdb *old_db,
			    struct mexi_file *old_files,
			    u64 old_file_count, u64 created)
{
	u64 i;
	int ret = 0;

	for (i = 0; i < package->file_count; i++) {
		struct mexi_file *file = &package->files[i];

		if (!file->written)
			continue;
		if (file->existed) {
			if (restore_file(file) < 0)
				ret = -EIO;
		} else if (i < created &&
			   io_fs_unlink(io_fs_root(), file->path) < 0)
			ret = -EIO;
	}
	for (i = 0; i < old_file_count; i++) {
		if (restore_file(&old_files[i]) < 0)
			ret = -EIO;
	}
	pkgdb_free(db);
	*db = *old_db;
	memset(old_db, 0, sizeof(*old_db));
	remove_backups(package->files, package->file_count);
	remove_backups(old_files, old_file_count);
	return ret;
}

static int install_archive(struct io_node *cwd, const char *archive_path)
{
	struct io_node *source;
	struct mexi_package package;
	struct pkgdb db;
	struct pkgdb old_db;
	struct pkgdb_package db_record;
	struct pkgdb_package *existing;
	struct mexi_file *old_files = NULL;
	u64 i;
	u64 created = 0;
	u64 old_file_count = 0;
	int need_app = 0;
	int need_lib = 0;
	int ret;

	if (io_auth_cred()->uid != 0) {
		io_print("pkg: install requires overlord\n");
		return -EPERM;
	}
	source = io_fs_lookup(archive_path, cwd);
	if (!source || !IO_IS_FILE(source->mode)) {
		io_print("pkg: archive is not a regular file\n");
		return -EINVAL;
	}
	ret = parse_archive(source, &package);
	if (ret < 0) {
		io_print("pkg: invalid or failed archive %s (%d)\n",
		       archive_path, ret);
		return ret;
	}
	memset(&db, 0, sizeof(db));
	memset(&old_db, 0, sizeof(old_db));
	ret = pkgdb_load(&db);
	if (ret < 0) {
		io_print("pkg: cannot load package database (%d)\n", ret);
		goto fail_package;
	}
	if (pkgdb_load(&old_db) < 0) {
		ret = -EIO;
		io_print("pkg: cannot snapshot package database\n");
		goto fail_db;
	}
	existing = pkgdb_find(&db, package.name);
	if (existing && version_compare(package.version, existing->version) < 0) {
		io_print("pkg: refusing downgrade from %s to %s\n",
		       existing->version, package.version);
		ret = -EPERM;
		goto fail_db;
	}
	if (!dependencies_satisfied(&db, &package)) {
		io_print("pkg: dependency is not installed at the required version\n");
		ret = -ENOENT;
		goto fail_db;
	}
	for (i = 0; i < package.file_count; i++) {
		struct mexi_file *file = &package.files[i];
		struct io_node *target = io_fs_lookup(file->path, io_fs_root());

		if (package_owned_by(&db, file->path, package.name)) {
			ret = -EEXIST;
			goto fail_db;
		}
		file->existed = !!target;
		if (file->record.kind == MEXI_FILE_APP)
			need_app = 1;
		else
			need_lib = 1;
	}
	if (need_app && (ret = package_dir("/iron/apps")) < 0)
		goto fail_db;
	if (need_lib && (ret = package_dir("/iron/libs")) < 0)
		goto fail_db;

	if (existing) {
		u64 old_entries = 0;

		for (i = 0; i < existing->file_count; i++) {
			char path[IO_PATH_MAX];
			u64 j;

			snprintf(path, sizeof(path), "%s%s",
				 existing->files[i].kind == MEXI_FILE_APP ?
				 "/iron/apps/" : "/iron/libs/",
				 existing->files[i].name);
			for (j = 0; j < package.file_count; j++) {
				if (!strcmp(package.files[j].path, path))
					break;
			}
			if (j == package.file_count)
				old_entries++;
		}
		if (old_entries > (u64)(~(size_t)0) / sizeof(*old_files)) {
			ret = -EFBIG;
			goto fail_db;
		}
		old_files = io_mem_zalloc((size_t)old_entries * sizeof(*old_files));
		if (old_entries && !old_files) {
			ret = -ENOMEM;
			goto fail_db;
		}
		for (i = 0; i < existing->file_count; i++) {
			char path[IO_PATH_MAX];
			u64 j;

			snprintf(path, sizeof(path), "%s%s",
				 existing->files[i].kind == MEXI_FILE_APP ?
				 "/iron/apps/" : "/iron/libs/",
				 existing->files[i].name);
			for (j = 0; j < package.file_count; j++) {
				if (!strcmp(package.files[j].path, path))
					break;
			}
			if (j != package.file_count)
				continue;
			if (!io_fs_lookup(path, io_fs_root())) {
				ret = -ENOENT;
				goto fail_db;
			}
			strcpy(old_files[old_file_count++].path, path);
		}
	}

	for (i = 0; i < package.file_count; i++) {
		struct mexi_file *file = &package.files[i];

		if (file->existed && (ret = backup_file(file, i)) < 0)
			goto rollback;
	}
	for (i = 0; i < old_file_count; i++) {
		if ((ret = backup_file(&old_files[i],
				       package.file_count + i)) < 0)
			goto rollback;
	}
	for (i = 0; i < package.file_count; i++) {
		struct mexi_file *file = &package.files[i];
		struct io_node *dest = io_fs_lookup(file->path, io_fs_root());
		u8 buffer[MEXI_IO_SIZE];
		u64 copied = 0;
		u32 crc = CRC32_INITIAL;
		u32 mode = file->record.kind == MEXI_FILE_APP ? 0755 : 0644;

		if (!dest)
			dest = io_fs_create_file(io_fs_root(), file->path);
		if (!dest) {
			ret = -EIO;
			goto rollback;
		}
		if (file->existed && (ret = io_fs_truncate(dest, 0)) < 0)
			goto rollback;
		while (copied < file->record.size) {
			size_t count = file->record.size - copied >
				       sizeof(buffer) ? sizeof(buffer) :
				       (size_t)(file->record.size - copied);

			ret = read_exact(source, buffer, count,
					 package.payload_start +
					 file->offset + copied);
			if (ret < 0)
				goto rollback;
			crc = crc32_update(crc, buffer, count);
			if (io_fs_write_at(dest, buffer, count, copied) !=
			    (ssize_t)count) {
				ret = -EIO;
				goto rollback;
			}
			copied += count;
		}
		if (crc32_finish(crc) != file->record.crc32 ||
		    io_fs_chmod(dest, mode) < 0 ||
		    io_fs_set_label(dest, "public_content_t") < 0) {
			ret = -EIO;
			goto rollback;
		}
		file->written = 1;
		if (!file->existed)
			created++;
	}
	for (i = 0; i < old_file_count; i++) {
		if (io_fs_unlink(io_fs_root(), old_files[i].path) < 0) {
			ret = -EIO;
			goto rollback;
		}
		old_files[i].written = 1;
	}

	ret = package_db_from_archive(&package, &db_record);
	if (ret < 0)
		goto rollback;
	if (existing)
		pkgdb_remove(&db, package.name);
	ret = pkgdb_add(&db, &db_record);
	if (ret < 0)
		goto rollback;
	ret = pkgdb_save(&db);
	if (ret < 0)
		goto rollback;
	remove_backups(package.files, package.file_count);
	remove_backups(old_files, old_file_count);
	io_mem_free(db_record.files);
	io_mem_free(db_record.dependencies);
	pkgdb_free(&db);
	pkgdb_free(&old_db);
	io_mem_free(package.files);
	io_mem_free(package.dependencies);
	io_mem_free(old_files);
	io_print("installed package %s %s (%llu files)\n", package.name,
	       package.version, (unsigned long long)package.file_count);
	return 0;

rollback:
	(void)rollback_install(&package, &db, &old_db, old_files,
			       old_file_count, created);
	io_mem_free(db_record.files);
	io_mem_free(db_record.dependencies);
	goto fail_package;
fail_db:
	pkgdb_free(&db);
	pkgdb_free(&old_db);
fail_package:
	io_mem_free(package.files);
	io_mem_free(package.dependencies);
	io_mem_free(old_files);
	io_print("pkg: invalid or failed archive %s (%d)\n", archive_path, ret);
	return ret < 0 ? ret : -EIO;
}

void cmd_mexi_install(struct io_node *cwd, const char *path)
{
	(void)install_archive(cwd, path);
}

int mexi_install_file(const char *path)
{
	return install_archive(io_fs_root(), path);
}

int mexi_archive_info(const char *path, struct mexi_archive_info *out)
{
	struct io_node *source;
	struct mexi_package package;
	u64 i;
	int ret;

	if (!out)
		return -EINVAL;
	memset(out, 0, sizeof(*out));
	source = io_fs_lookup(path, io_fs_root());
	if (!source || !IO_IS_FILE(source->mode))
		return -ENOENT;
	ret = parse_archive(source, &package);
	if (ret < 0)
		return ret;
	if (package.dependency_count > MEXI_ARCHIVE_DEPS_MAX) {
		ret = -E2BIG;
		goto out;
	}
	strcpy(out->name, package.name);
	strcpy(out->version, package.version);
	out->dependency_count = (u32)package.dependency_count;
	for (i = 0; i < package.dependency_count; i++) {
		strcpy(out->dependencies[i].name,
		       package.dependencies[i].name);
		strcpy(out->dependencies[i].version,
		       package.dependencies[i].version);
	}
	ret = 0;
out:
	io_mem_free(package.files);
	io_mem_free(package.dependencies);
	return ret;
}
