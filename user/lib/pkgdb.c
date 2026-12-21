/* SPDX-License-Identifier: GPL-2.0 */
#include <ironos/io/crypto.h>
#include <ironos/io/errno.h>
#include <ironos/io/fs.h>
#include <ironos/io/memory.h>
#include <ironos/io/pkgdb.h>
#include <ironos/io/string.h>

#define PKGDB_MAGIC "MEXIDB01"
#define PKGDB_VERSION 1
#define PKGDB_IO_SIZE 2048

struct pkgdb_header {
	u8 magic[8];
	u32 version;
	u64 count;
	u32 crc32;
} __attribute__((packed));

struct pkgdb_package_header {
	char name[PKGDB_NAME_MAX];
	char version[PKGDB_VERSION_MAX];
	u64 file_count;
	u64 dependency_count;
} __attribute__((packed));

struct pkgdb_file_record {
	u32 kind;
	char name[64];
} __attribute__((packed));

struct pkgdb_dependency_record {
	char name[PKGDB_NAME_MAX];
	char version[PKGDB_VERSION_MAX];
} __attribute__((packed));

static int read_exact(struct io_node *inode, void *buffer, size_t size, u64 pos)
{
	u8 *out = buffer;
	size_t done = 0;

	while (done < size) {
		ssize_t n = io_fs_read_at(inode, out + done, size - done,
				     pos + done);

		if (n <= 0)
			return n < 0 ? (int)n : -EIO;
		done += (size_t)n;
	}
	return 0;
}

static int write_exact(struct io_node *inode, const void *buffer, size_t size,
		       u64 pos)
{
	ssize_t n = io_fs_write_at(inode, buffer, size, pos);

	return n == (ssize_t)size ? 0 : n < 0 ? (int)n : -EIO;
}

static int valid_field(const char *value, size_t size)
{
	size_t i;
	size_t length = 0;

	while (length < size && value[length])
		length++;
	if (!length || length == size)
		return 0;
	for (i = 0; i < length; i++) {
		char c = value[i];

		if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
		      (c >= '0' && c <= '9') || c == '.' || c == '_' ||
		      c == '-' || c == '+'))
			return 0;
	}
	return strcmp(value, ".") && strcmp(value, "..");
}

static int crc_range(struct io_node *inode, u64 pos, u64 size, u32 *crc_out)
{
	u8 buffer[PKGDB_IO_SIZE];
	u32 crc = CRC32_INITIAL;

	while (size) {
		size_t count = size > sizeof(buffer) ?
			       sizeof(buffer) : (size_t)size;
		int ret = read_exact(inode, buffer, count, pos);

		if (ret < 0)
			return ret;
		crc = crc32_update(crc, buffer, count);
		pos += count;
		size -= count;
	}
	*crc_out = crc32_finish(crc);
	return 0;
}

void pkgdb_free(struct pkgdb *db)
{
	u64 i;

	if (!db)
		return;
	for (i = 0; i < db->count; i++) {
		io_mem_free(db->packages[i].files);
		io_mem_free(db->packages[i].dependencies);
	}
	io_mem_free(db->packages);
	memset(db, 0, sizeof(*db));
}

int pkgdb_load(struct pkgdb *db)
{
	struct pkgdb_header header;
	struct io_node *inode;
	u64 pos = sizeof(header);
	u64 i;
	u32 crc;
	int ret;

	memset(db, 0, sizeof(*db));
	inode = io_fs_lookup(PKGDB_PATH, io_fs_root());
	if (!inode)
		return 0;
	if (!IO_IS_FILE(inode->mode) || inode->size < sizeof(header))
		return -EIO;
	ret = read_exact(inode, &header, sizeof(header), 0);
	if (ret < 0 || memcmp(header.magic, PKGDB_MAGIC, 8) ||
	    header.version != PKGDB_VERSION ||
	    header.count > (inode->size - sizeof(header)) /
			   (sizeof(struct pkgdb_package_header) +
			    sizeof(struct pkgdb_file_record)))
		return -EINVAL;
	ret = crc_range(inode, sizeof(header), inode->size - sizeof(header),
			&crc);
	if (ret < 0 || crc != header.crc32)
		return -EIO;
	if (header.count > (u64)(~(size_t)0) / sizeof(*db->packages))
		return -EFBIG;
	db->packages = io_mem_zalloc((size_t)header.count *
			       sizeof(*db->packages));
	if (header.count && !db->packages)
		return -ENOMEM;
	db->count = header.count;

	for (i = 0; i < header.count; i++) {
		struct pkgdb_package *package = &db->packages[i];
		struct pkgdb_package_header record;
		u64 j;

		ret = read_exact(inode, &record, sizeof(record), pos);
		if (ret < 0)
			goto fail;
		pos += sizeof(record);
		if (!valid_field(record.name, sizeof(record.name)) ||
		    !valid_field(record.version, sizeof(record.version)) ||
		    !record.file_count ||
		    record.file_count > (u64)(~(size_t)0) /
					sizeof(*package->files) ||
		    record.dependency_count >
		    (u64)(~(size_t)0) / sizeof(*package->dependencies))
			goto invalid;
		memcpy(package->name, record.name, sizeof(package->name));
		memcpy(package->version, record.version,
		       sizeof(package->version));
		package->file_count = record.file_count;
		package->dependency_count = record.dependency_count;
		package->files = io_mem_zalloc((size_t)record.file_count *
					 sizeof(*package->files));
		if (!package->files)
			goto oom;
		for (j = 0; j < record.file_count; j++) {
			struct pkgdb_file_record file;

			ret = read_exact(inode, &file, sizeof(file), pos);
			if (ret < 0)
				goto fail;
			pos += sizeof(file);
			if ((file.kind != 1 && file.kind != 2) ||
			    !valid_field(file.name, sizeof(file.name)))
				goto invalid;
			package->files[j].kind = file.kind;
			memcpy(package->files[j].name, file.name,
			       sizeof(file.name));
		}
		if (record.dependency_count) {
			package->dependencies =
				io_mem_zalloc((size_t)record.dependency_count *
					sizeof(*package->dependencies));
			if (!package->dependencies)
				goto oom;
		}
		for (j = 0; j < record.dependency_count; j++) {
			struct pkgdb_dependency_record dependency;

			ret = read_exact(inode, &dependency,
					 sizeof(dependency), pos);
			if (ret < 0)
				goto fail;
			pos += sizeof(dependency);
			if (!valid_field(dependency.name,
					 sizeof(dependency.name)) ||
			    !valid_field(dependency.version,
					 sizeof(dependency.version)))
				goto invalid;
			memcpy(package->dependencies[j].name,
			       dependency.name, sizeof(dependency.name));
			memcpy(package->dependencies[j].version,
			       dependency.version,
			       sizeof(dependency.version));
		}
	}
	if (pos != inode->size)
		goto invalid;
	return 0;

oom:
	ret = -ENOMEM;
	goto fail;
invalid:
	ret = -EINVAL;
fail:
	pkgdb_free(db);
	return ret;
}

static int update_crc(struct io_node *inode, u64 pos, u64 size, u32 *crc)
{
	u8 buffer[PKGDB_IO_SIZE];

	while (size) {
		size_t count = size > sizeof(buffer) ?
			       sizeof(buffer) : (size_t)size;
		ssize_t n = io_fs_read_at(inode, buffer, count, pos);

		if (n <= 0)
			return n < 0 ? (int)n : -EIO;
		*crc = crc32_update(*crc, buffer, (size_t)n);
		pos += (u64)n;
		size -= (u64)n;
	}
	return 0;
}

int pkgdb_save(const struct pkgdb *db)
{
	struct pkgdb_header header;
	struct io_node *inode;
	u64 pos = sizeof(header);
	u64 i;
	u32 crc = CRC32_INITIAL;
	int ret;

	if (!io_fs_lookup("/iron/cfg", io_fs_root())) {
		ret = io_fs_mkdir(io_fs_root(), "/iron/cfg");
		if (ret < 0 && ret != -EEXIST)
			return ret;
	}
	inode = io_fs_lookup(PKGDB_PATH, io_fs_root());
	if (!inode)
		inode = io_fs_create_file(io_fs_root(), PKGDB_PATH);
	if (!inode)
		return -EIO;
	ret = io_fs_truncate(inode, 0);
	if (ret < 0)
		return ret;
	memset(&header, 0, sizeof(header));
	memcpy(header.magic, PKGDB_MAGIC, sizeof(header.magic));
	header.version = PKGDB_VERSION;
	header.count = db->count;
	ret = write_exact(inode, &header, sizeof(header), 0);
	if (ret < 0)
		return ret;

	for (i = 0; i < db->count; i++) {
		const struct pkgdb_package *package = &db->packages[i];
		struct pkgdb_package_header record;
		u64 j;

		memset(&record, 0, sizeof(record));
		memcpy(record.name, package->name, sizeof(record.name));
		memcpy(record.version, package->version, sizeof(record.version));
		record.file_count = package->file_count;
		record.dependency_count = package->dependency_count;
		ret = write_exact(inode, &record, sizeof(record), pos);
		if (ret < 0)
			return ret;
		pos += sizeof(record);
		for (j = 0; j < package->file_count; j++) {
			struct pkgdb_file_record file;

			memset(&file, 0, sizeof(file));
			file.kind = package->files[j].kind;
			memcpy(file.name, package->files[j].name,
			       sizeof(file.name));
			ret = write_exact(inode, &file, sizeof(file), pos);
			if (ret < 0)
				return ret;
			pos += sizeof(file);
		}
		for (j = 0; j < package->dependency_count; j++) {
			struct pkgdb_dependency_record dependency;

			memset(&dependency, 0, sizeof(dependency));
			memcpy(dependency.name,
			       package->dependencies[j].name,
			       sizeof(dependency.name));
			memcpy(dependency.version,
			       package->dependencies[j].version,
			       sizeof(dependency.version));
			ret = write_exact(inode, &dependency,
					 sizeof(dependency), pos);
			if (ret < 0)
				return ret;
			pos += sizeof(dependency);
		}
	}
	ret = update_crc(inode, sizeof(header), pos - sizeof(header), &crc);
	if (ret < 0)
		return ret;
	header.crc32 = crc32_finish(crc);
	return write_exact(inode, &header, sizeof(header), 0);
}

struct pkgdb_package *pkgdb_find(struct pkgdb *db, const char *name)
{
	u64 i;

	for (i = 0; i < db->count; i++) {
		if (!strcmp(db->packages[i].name, name))
			return &db->packages[i];
	}
	return NULL;
}

int pkgdb_remove(struct pkgdb *db, const char *name)
{
	struct pkgdb_package *package = pkgdb_find(db, name);
	u64 index;

	if (!package)
		return -ENOENT;
	index = (u64)(package - db->packages);
	io_mem_free(package->files);
	io_mem_free(package->dependencies);
	if (index + 1 < db->count)
		memmove(package, package + 1,
			(size_t)(db->count - index - 1) *
			sizeof(*package));
	db->count--;
	return 0;
}

int pkgdb_add(struct pkgdb *db, const struct pkgdb_package *package)
{
	struct pkgdb_package *grown;
	struct pkgdb_package *slot;
	u64 count = db->count + 1;

	if (pkgdb_find(db, package->name))
		return -EEXIST;
	if (count < db->count ||
	    count > (u64)(~(size_t)0) / sizeof(*db->packages))
		return -EFBIG;
	grown = io_mem_realloc(db->packages, (size_t)count * sizeof(*db->packages));
	if (!grown)
		return -ENOMEM;
	db->packages = grown;
	slot = &db->packages[db->count++];
	memset(slot, 0, sizeof(*slot));
	memcpy(slot->name, package->name, sizeof(slot->name));
	memcpy(slot->version, package->version, sizeof(slot->version));
	slot->file_count = package->file_count;
	slot->dependency_count = package->dependency_count;
	if (package->file_count) {
		slot->files = io_mem_alloc((size_t)package->file_count *
				      sizeof(*slot->files));
		if (!slot->files)
			goto fail;
		memcpy(slot->files, package->files,
		       (size_t)package->file_count * sizeof(*slot->files));
	}
	if (package->dependency_count) {
		slot->dependencies =
			io_mem_alloc((size_t)package->dependency_count *
				sizeof(*slot->dependencies));
		if (!slot->dependencies)
			goto fail;
		memcpy(slot->dependencies, package->dependencies,
		       (size_t)package->dependency_count *
		       sizeof(*slot->dependencies));
	}
	return 0;

fail:
	io_mem_free(slot->files);
	io_mem_free(slot->dependencies);
	db->count--;
	return -ENOMEM;
}

int pkgdb_version_compare(const char *a, const char *b)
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

int pkgdb_version_match(const char *installed, const char *constraint)
{
	int cmp;

	if (!constraint || !*constraint || !strcmp(constraint, "*") ||
	    !strcmp(constraint, "any"))
		return 1;
	if (!strncmp(constraint, ">=", 2)) {
		cmp = pkgdb_version_compare(installed, constraint + 2);
		return cmp >= 0;
	}
	if (!strncmp(constraint, "<=", 2)) {
		cmp = pkgdb_version_compare(installed, constraint + 2);
		return cmp <= 0;
	}
	if (!strncmp(constraint, "==", 2)) {
		cmp = pkgdb_version_compare(installed, constraint + 2);
		return cmp == 0;
	}
	if (!strncmp(constraint, "!=", 2)) {
		cmp = pkgdb_version_compare(installed, constraint + 2);
		return cmp != 0;
	}
	if (constraint[0] == '>') {
		cmp = pkgdb_version_compare(installed, constraint + 1);
		return cmp > 0;
	}
	if (constraint[0] == '<') {
		cmp = pkgdb_version_compare(installed, constraint + 1);
		return cmp < 0;
	}
	if (constraint[0] == '=') {
		cmp = pkgdb_version_compare(installed, constraint + 1);
		return cmp == 0;
	}
	return pkgdb_version_compare(installed, constraint) == 0;
}

int pkgdb_dependencies_satisfied(const struct pkgdb *db,
				 const struct pkgdb_package *package)
{
	u64 i;

	for (i = 0; i < package->dependency_count; i++) {
		const struct pkgdb_package *dependency =
			pkgdb_find((struct pkgdb *)db,
				   package->dependencies[i].name);

		if (!dependency ||
		    !pkgdb_version_match(dependency->version,
					 package->dependencies[i].version))
			return 0;
	}
	return 1;
}

int pkgdb_remove_file(struct pkgdb *db, u32 kind, const char *name)
{
	u64 i;
	u64 j;

	for (i = 0; i < db->count; i++) {
		struct pkgdb_package *package = &db->packages[i];

		for (j = 0; j < package->file_count; j++) {
			if (package->files[j].kind != kind ||
			    strcmp(package->files[j].name, name))
				continue;
			if (package->file_count == 1 &&
			    pkgdb_package_used(db, package->name))
				return -EBUSY;
			if (j + 1 < package->file_count)
				memmove(&package->files[j],
					&package->files[j + 1],
					(size_t)(package->file_count - j - 1) *
					sizeof(*package->files));
			package->file_count--;
			if (!package->file_count) {
				char package_name[PKGDB_NAME_MAX];

				memcpy(package_name, package->name,
				       sizeof(package_name));
				return pkgdb_remove(db, package_name);
			}
			return 0;
		}
	}
	return -ENOENT;
}

int pkgdb_package_used(const struct pkgdb *db, const char *name)
{
	u64 i;
	u64 j;

	for (i = 0; i < db->count; i++) {
		for (j = 0; j < db->packages[i].dependency_count; j++) {
			if (!strcmp(db->packages[i].dependencies[j].name, name))
				return 1;
		}
	}
	return 0;
}
