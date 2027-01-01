/* SPDX-License-Identifier: GPL-2.0 */
#include <ironos/io/crypto.h>
#include <ironos/io/errno.h>
#include <ironos/io/fs.h>
#include <ironos/io/mexi.h>
#include <ironos/io/memory.h>
#include <ironos/io/print.h>
#include <ironos/io/auth.h>
#include <ironos/io/string.h>

#include "shell.h"

#define MEXI_CREATE_IO_SIZE 2048
#define MEXI_MANIFEST_LINE_SIZE (IO_PATH_MAX + 16)

struct package_source {
	u32 kind;
	u64 size;
	u32 crc32;
	char name[64];
	char path[IO_PATH_MAX];
	struct io_node *inode;
};

struct package_dependency {
	char name[64];
	char version[32];
};

struct package_manifest {
	struct package_source *files;
	u64 count;
	size_t capacity;
	struct package_dependency *dependencies;
	u64 dependency_count;
	size_t dependency_capacity;
};

static int package_component_valid(const char *name, size_t max_length)
{
	size_t length = strlen(name);
	size_t i;

	if (!length || length >= max_length)
		return 0;
	for (i = 0; i < length; i++) {
		char c = name[i];

		if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
		      (c >= '0' && c <= '9') || c == '.' || c == '_' ||
		      c == '-' || c == '+'))
			return 0;
	}
	return strcmp(name, ".") && strcmp(name, "..");
}

static int package_source_crc(struct package_source *file, u32 *out)
{
	u8 buffer[MEXI_CREATE_IO_SIZE];
	u64 pos = 0;
	u32 crc = CRC32_INITIAL;

	while (pos < file->size) {
		size_t count = file->size - pos > sizeof(buffer) ?
			       sizeof(buffer) : (size_t)(file->size - pos);
		ssize_t n = io_fs_read_at(file->inode, buffer, count, pos);

		if (n <= 0)
			return n < 0 ? (int)n : -EIO;
		crc = crc32_update(crc, buffer, (size_t)n);
		pos += (u64)n;
	}
	*out = crc32_finish(crc);
	return 0;
}

static int package_manifest_add(struct package_manifest *manifest,
				struct io_node *cwd, u32 kind,
				const char *path)
{
	struct package_source *file;
	struct package_source *grown;
	const char *name = io_fs_basename(path);
	size_t path_len = strlen(path);
	u32 crc;
	int ret;

	if (!path_len || path_len >= IO_PATH_MAX ||
	    !package_component_valid(name, sizeof(file->name)))
		return -EINVAL;
	if (manifest->count == manifest->capacity) {
		size_t capacity = manifest->capacity ? manifest->capacity * 2 : 8;

		if (capacity < manifest->capacity ||
		    capacity > (size_t)(~(size_t)0) / sizeof(*manifest->files))
			return -EFBIG;
		grown = io_mem_realloc(manifest->files,
				 capacity * sizeof(*manifest->files));
		if (!grown)
			return -ENOMEM;
		manifest->files = grown;
		manifest->capacity = capacity;
	}

	file = &manifest->files[manifest->count];
	memset(file, 0, sizeof(*file));
	file->kind = kind;
	strcpy(file->path, path);
	strcpy(file->name, name);
	file->inode = io_fs_lookup(path, cwd);
	if (!file->inode || !IO_IS_FILE(file->inode->mode))
		return -ENOENT;
	if (!file->inode->size)
		return -EINVAL;
	file->size = file->inode->size;
	ret = package_source_crc(file, &crc);
	if (ret < 0)
		return ret;
	file->crc32 = crc;
	manifest->count++;
	return 0;
}

static int package_dependency_add(struct package_manifest *manifest,
				  const char *name, const char *version)
{
	struct package_dependency *grown;
	u64 i;
	size_t capacity;

	if (!package_component_valid(name, 64) ||
	    !package_component_valid(version, 32))
		return -EINVAL;
	for (i = 0; i < manifest->dependency_count; i++) {
		if (!strcmp(manifest->dependencies[i].name, name))
			return -EEXIST;
	}
	if (manifest->dependency_count == manifest->dependency_capacity) {
		capacity = manifest->dependency_capacity ?
			   manifest->dependency_capacity * 2 : 4;
		if (capacity < manifest->dependency_capacity ||
		    capacity > (size_t)(~(size_t)0) /
			       sizeof(*manifest->dependencies))
			return -EFBIG;
		grown = io_mem_realloc(manifest->dependencies,
				 capacity * sizeof(*manifest->dependencies));
		if (!grown)
			return -ENOMEM;
		manifest->dependencies = grown;
		manifest->dependency_capacity = capacity;
	}
	grown = &manifest->dependencies[manifest->dependency_count++];
	memset(grown, 0, sizeof(*grown));
	strcpy(grown->name, name);
	strcpy(grown->version, version);
	return 0;
}

static int package_manifest_line(struct package_manifest *manifest,
				 struct io_node *cwd, char *line)
{
	char *kind;
	char *path;
	char *version;
	u32 file_kind;

	while (*line == ' ' || *line == '\t')
		line++;
	if (!*line || *line == '#')
		return 0;
	kind = line;
	while (*line && *line != ' ' && *line != '\t')
		line++;
	if (!*line)
		return -EINVAL;
	*line++ = '\0';
	while (*line == ' ' || *line == '\t')
		line++;
	if (!*line || *line == '#')
		return -EINVAL;
	path = line;
	while (*line && *line != ' ' && *line != '\t')
		line++;
	if (*line) {
		*line++ = '\0';
		while (*line == ' ' || *line == '\t')
			line++;
		if (*line && *line != '#')
			return -EINVAL;
	}
	if (!strcmp(kind, "app"))
		file_kind = MEXI_FILE_APP;
	else if (!strcmp(kind, "lib"))
		file_kind = MEXI_FILE_LIB;
	else if (!strcmp(kind, "dep")) {
		version = path;
		while (*version && *version != ' ' && *version != '\t')
			version++;
		if (!*version)
			return -EINVAL;
		*version++ = '\0';
		while (*version == ' ' || *version == '\t')
			version++;
		if (!*version)
			return -EINVAL;
		if (strchr(version, ' ') || strchr(version, '\t'))
			return -EINVAL;
		return package_dependency_add(manifest, path, version);
	}
	else
		return -EINVAL;
	return package_manifest_add(manifest, cwd, file_kind, path);
}

static int package_manifest_read(struct package_manifest *manifest,
				 struct io_node *cwd, const char *path)
{
	struct io_node *inode = io_fs_lookup(path, cwd);
	char line[MEXI_MANIFEST_LINE_SIZE];
	u64 pos = 0;
	size_t line_len = 0;

	if (!inode || !IO_IS_FILE(inode->mode))
		return -ENOENT;
	while (pos < inode->size) {
		u8 buffer[MEXI_CREATE_IO_SIZE];
		size_t count = inode->size - pos > sizeof(buffer) ?
			       sizeof(buffer) : (size_t)(inode->size - pos);
		ssize_t n = io_fs_read_at(inode, buffer, count, pos);
		size_t i;

		if (n <= 0)
			return n < 0 ? (int)n : -EIO;
		pos += (u64)n;
		for (i = 0; i < (size_t)n; i++) {
			char c = (char)buffer[i];

			if (c == '\n') {
				if (line_len && line[line_len - 1] == '\r')
					line_len--;
				line[line_len] = '\0';
				{
					int ret = package_manifest_line(
						manifest, cwd, line);

					if (ret < 0)
						return ret;
				}
				line_len = 0;
				continue;
			}
			if (line_len + 1 >= sizeof(line))
				return -E2BIG;
			line[line_len++] = c;
		}
	}
	if (line_len) {
		line[line_len] = '\0';
		return package_manifest_line(manifest, cwd, line);
	}
	return 0;
}

static int package_write(struct io_node *output, const void *data, size_t size,
			 u64 *offset)
{
	ssize_t written = io_fs_write_at(output, data, size, *offset);

	if (written != (ssize_t)size)
		return written < 0 ? (int)written : -EIO;
	*offset += size;
	return 0;
}

void cmd_mexi_create(struct io_node *cwd, const char *name,
		     const char *version, const char *manifest_path,
		     const char *output_path)
{
	static const u8 magic[8] = {
		'M', 'E', 'X', 'I', '\r', '\n', 0x1a, '\n'
	};
	struct package_manifest manifest = { 0 };
	struct mexi_header header;
	struct io_node *output = NULL;
	u8 buffer[MEXI_CREATE_IO_SIZE];
	u64 payload_size = 0;
	u64 offset = 0;
	u64 i;
	int ret;

	if (io_auth_cred()->uid != 0) {
		io_print("pkg: create requires overlord\n");
		return;
	}
	if (!package_component_valid(name, sizeof(header.package_name)) ||
	    !package_component_valid(version, sizeof(header.package_version))) {
		io_print("pkg: invalid package name or version\n");
		return;
	}
	if (io_fs_lookup(output_path, cwd)) {
		io_print("pkg: output already exists: %s\n", output_path);
		return;
	}
	ret = package_manifest_read(&manifest, cwd, manifest_path);
	if (ret < 0 || !manifest.count) {
		io_print("pkg: cannot read manifest %s (%d)\n", manifest_path,
		       ret < 0 ? ret : -EINVAL);
		goto done;
	}
	for (i = 0; i < manifest.count; i++) {
		if (manifest.files[i].size > ~(u64)0 - payload_size) {
			ret = -EFBIG;
			goto failed;
		}
		payload_size += manifest.files[i].size;
	}

	memset(&header, 0, sizeof(header));
	memcpy(header.magic, magic, sizeof(magic));
	header.version = MEXI_VERSION;
	header.header_size = sizeof(header);
	header.file_count = manifest.count;
	header.dependency_count = manifest.dependency_count;
	strcpy(header.package_name, name);
	strcpy(header.package_version, version);
	header.payload_size = payload_size;

	output = io_fs_create_file(cwd, output_path);
	if (!output) {
		ret = -EIO;
		goto failed;
	}
	ret = io_fs_chmod(output, 0600);
	if (ret < 0)
		goto failed;
	ret = package_write(output, &header, sizeof(header), &offset);
	if (ret < 0)
		goto failed;
	for (i = 0; i < manifest.count; i++) {
		struct mexi_record record;

		memset(&record, 0, sizeof(record));
		record.kind = manifest.files[i].kind;
		record.size = manifest.files[i].size;
		record.crc32 = manifest.files[i].crc32;
		strcpy(record.name, manifest.files[i].name);
		ret = package_write(output, &record, sizeof(record), &offset);
		if (ret < 0)
			goto failed;
	}
	for (i = 0; i < manifest.dependency_count; i++) {
		struct mexi_dependency dependency;

		memset(&dependency, 0, sizeof(dependency));
		strcpy(dependency.name, manifest.dependencies[i].name);
		strcpy(dependency.version, manifest.dependencies[i].version);
		ret = package_write(output, &dependency, sizeof(dependency),
				    &offset);
		if (ret < 0)
			goto failed;
	}
	for (i = 0; i < manifest.count; i++) {
		struct package_source *file = &manifest.files[i];
		u64 pos = 0;
		u32 crc = CRC32_INITIAL;

		while (pos < file->size) {
			size_t count = file->size - pos > sizeof(buffer) ?
				       sizeof(buffer) : (size_t)(file->size - pos);
			ssize_t n = io_fs_read_at(file->inode, buffer, count, pos);

			if (n <= 0) {
				ret = n < 0 ? (int)n : -EIO;
				goto failed;
			}
			crc = crc32_update(crc, buffer, (size_t)n);
			ret = package_write(output, buffer, (size_t)n, &offset);
			if (ret < 0)
				goto failed;
			pos += (u64)n;
		}
		if (crc32_finish(crc) != file->crc32) {
			ret = -EIO;
			goto failed;
		}
	}
	ret = io_fs_chmod(output, 0644);
	if (ret < 0 || io_fs_set_label(output, "public_content_t") < 0) {
		ret = -EIO;
		goto failed;
	}
	io_print("created package %s %s: %llu files, %llu bytes (%s)\n",
	       name, version, (unsigned long long)manifest.count,
	       (unsigned long long)payload_size, output_path);
	goto done;

failed:
	if (output)
		(void)io_fs_unlink(cwd, output_path);
	io_print("pkg: create failed (%d)\n", ret);
done:
	io_mem_free(manifest.files);
	io_mem_free(manifest.dependencies);
}
