/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Host-side MEXI v3 archive and repository metadata builder.
 *
 * Layouts mirror include/kernel/mexi.h and include/kernel/pkgrepo.h; keep
 * the packed structs and sizes in sync with those headers.
 */
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define MEXI_VERSION 3
#define MEXI_FILE_APP 1
#define MEXI_FILE_LIB 2
#define MEXI_MAX_FILES 32
#define MEXI_MAX_DEPS 16

struct mexi_file_arg {
	uint32_t kind;
	const char *name;
	const char *host_path;
	uint8_t *data;
	size_t size;
	uint32_t crc32;
};

struct mexi_dep_arg {
	const char *name;
	const char *version;
};

struct mexi_header {
	uint8_t magic[8];
	uint32_t version;
	uint32_t header_size;
	uint64_t file_count;
	uint64_t dependency_count;
	char package_name[64];
	char package_version[32];
	uint64_t payload_size;
} __attribute__((packed));

struct mexi_record {
	uint32_t kind;
	uint32_t reserved;
	uint64_t size;
	uint32_t crc32;
	char name[64];
} __attribute__((packed));

struct mexi_dependency {
	char name[64];
	char version[32];
} __attribute__((packed));

struct pkgrepo_header {
	uint8_t magic[8];
	uint32_t version;
	uint64_t count;
	uint64_t timestamp;
} __attribute__((packed));

struct pkgrepo_entry {
	char name[64];
	char version[32];
	uint8_t sha256[32];
	char path[384];
} __attribute__((packed));

_Static_assert(sizeof(struct mexi_header) == 136, "MEXI header layout");
_Static_assert(sizeof(struct mexi_record) == 84, "MEXI record layout");
_Static_assert(sizeof(struct mexi_dependency) == 96, "MEXI dependency layout");
_Static_assert(sizeof(struct pkgrepo_header) == 28, "repo header layout");
_Static_assert(sizeof(struct pkgrepo_entry) == 512, "repo entry layout");

static uint32_t crc32_buf(const uint8_t *data, size_t size)
{
	uint32_t crc = 0xffffffffu;
	size_t i;
	int bit;

	for (i = 0; i < size; i++) {
		crc ^= data[i];
		for (bit = 0; bit < 8; bit++)
			crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1u)));
	}
	return ~crc;
}

static int copy_field(char *out, size_t out_size, const char *input)
{
	size_t length = strlen(input);

	if (!length || length >= out_size) {
		fprintf(stderr, "mexi-pack: field too long: %s\n", input);
		return -EINVAL;
	}
	memcpy(out, input, length + 1);
	return 0;
}

static int read_file(const char *path, uint8_t **data, size_t *size)
{
	FILE *file = fopen(path, "rb");
	long length;
	uint8_t *buffer;

	if (!file) {
		fprintf(stderr, "mexi-pack: cannot open %s: %s\n", path,
			strerror(errno));
		return -errno;
	}
	if (fseek(file, 0, SEEK_END) != 0 || (length = ftell(file)) < 0 ||
	    fseek(file, 0, SEEK_SET) != 0) {
		fclose(file);
		fprintf(stderr, "mexi-pack: cannot size %s\n", path);
		return -EIO;
	}
	if (!length) {
		fclose(file);
		fprintf(stderr, "mexi-pack: empty file %s\n", path);
		return -EINVAL;
	}
	buffer = malloc((size_t)length);
	if (!buffer) {
		fclose(file);
		return -ENOMEM;
	}
	if (fread(buffer, 1, (size_t)length, file) != (size_t)length) {
		free(buffer);
		fclose(file);
		fprintf(stderr, "mexi-pack: short read %s\n", path);
		return -EIO;
	}
	fclose(file);
	*data = buffer;
	*size = (size_t)length;
	return 0;
}

static int write_all(FILE *file, const void *data, size_t size)
{
	if (size && fwrite(data, 1, size, file) != size)
		return -EIO;
	return 0;
}

static int hex_nibble(char c)
{
	if (c >= '0' && c <= '9')
		return c - '0';
	if (c >= 'a' && c <= 'f')
		return c - 'a' + 10;
	if (c >= 'A' && c <= 'F')
		return c - 'A' + 10;
	return -1;
}

static int parse_sha256(const char *text, uint8_t *out)
{
	size_t i;

	if (strlen(text) != 64)
		return -EINVAL;
	for (i = 0; i < 32; i++) {
		int high = hex_nibble(text[i * 2]);
		int low = hex_nibble(text[i * 2 + 1]);

		if (high < 0 || low < 0)
			return -EINVAL;
		out[i] = (uint8_t)((high << 4) | low);
	}
	return 0;
}

static int pack_command(int argc, char **argv)
{
	struct mexi_header header;
	struct mexi_file_arg files[MEXI_MAX_FILES];
	struct mexi_dep_arg deps[MEXI_MAX_DEPS];
	size_t file_count = 0;
	size_t dep_count = 0;
	size_t payload_size = 0;
	FILE *out;
	size_t i;
	int arg;
	int ret;

	if (argc < 4) {
		fprintf(stderr, "usage: mexi-pack pack <name> <version> <out> "
			"[--app <name> <file>] [--lib <name> <file>] "
			"[--dep <name> <version>]\n");
		return 1;
	}
	memset(files, 0, sizeof(files));
	for (arg = 4; arg < argc; arg++) {
		if (!strcmp(argv[arg], "--app") || !strcmp(argv[arg], "--lib")) {
			if (arg + 2 >= argc || file_count == MEXI_MAX_FILES) {
				fprintf(stderr, "mexi-pack: bad --app/--lib\n");
				return 1;
			}
			files[file_count].kind = !strcmp(argv[arg], "--app") ?
						 MEXI_FILE_APP : MEXI_FILE_LIB;
			files[file_count].name = argv[arg + 1];
			files[file_count].host_path = argv[arg + 2];
			file_count++;
			arg += 2;
		} else if (!strcmp(argv[arg], "--dep")) {
			if (arg + 2 >= argc || dep_count == MEXI_MAX_DEPS) {
				fprintf(stderr, "mexi-pack: bad --dep\n");
				return 1;
			}
			deps[dep_count].name = argv[arg + 1];
			deps[dep_count].version = argv[arg + 2];
			dep_count++;
			arg += 2;
		} else {
			fprintf(stderr, "mexi-pack: unknown option %s\n", argv[arg]);
			return 1;
		}
	}
	if (!file_count) {
		fprintf(stderr, "mexi-pack: at least one --app or --lib is required\n");
		return 1;
	}
	for (i = 0; i < file_count; i++) {
		ret = read_file(files[i].host_path, &files[i].data,
				&files[i].size);
		if (ret < 0)
			return 1;
		if (files[i].size > UINT32_MAX) {
			fprintf(stderr, "mexi-pack: file too large\n");
			return 1;
		}
		files[i].crc32 = crc32_buf(files[i].data, files[i].size);
		payload_size += files[i].size;
	}
	memset(&header, 0, sizeof(header));
	memcpy(header.magic, "MEXI\r\n\x1a\n", 8);
	header.version = MEXI_VERSION;
	header.header_size = sizeof(header);
	header.file_count = file_count;
	header.dependency_count = dep_count;
	if (copy_field(header.package_name, sizeof(header.package_name),
		       argv[1]) < 0 ||
	    copy_field(header.package_version, sizeof(header.package_version),
		       argv[2]) < 0)
		return 1;
	header.payload_size = payload_size;

	out = fopen(argv[3], "wb");
	if (!out) {
		fprintf(stderr, "mexi-pack: cannot create %s: %s\n", argv[3],
			strerror(errno));
		return 1;
	}
	ret = write_all(out, &header, sizeof(header));
	for (i = 0; ret == 0 && i < file_count; i++) {
		struct mexi_record record;

		memset(&record, 0, sizeof(record));
		record.kind = files[i].kind;
		record.size = files[i].size;
		record.crc32 = files[i].crc32;
		if (copy_field(record.name, sizeof(record.name),
			       files[i].name) < 0) {
			ret = -EINVAL;
			break;
		}
		ret = write_all(out, &record, sizeof(record));
	}
	for (i = 0; ret == 0 && i < dep_count; i++) {
		struct mexi_dependency dependency;

		memset(&dependency, 0, sizeof(dependency));
		if (copy_field(dependency.name, sizeof(dependency.name),
			       deps[i].name) < 0 ||
		    copy_field(dependency.version, sizeof(dependency.version),
			       deps[i].version) < 0) {
			ret = -EINVAL;
			break;
		}
		ret = write_all(out, &dependency, sizeof(dependency));
	}
	for (i = 0; ret == 0 && i < file_count; i++)
		ret = write_all(out, files[i].data, files[i].size);
	if (fclose(out) != 0 && ret == 0)
		ret = -EIO;
	for (i = 0; i < file_count; i++)
		free(files[i].data);
	if (ret < 0) {
		fprintf(stderr, "mexi-pack: write failed\n");
		return 1;
	}
	return 0;
}

static int meta_command(int argc, char **argv)
{
	struct pkgrepo_header header;
	FILE *out;
	size_t count;
	size_t i;
	int arg;

	if (argc < 6 || (argc - 2) % 4) {
		fprintf(stderr, "usage: mexi-pack meta <out> "
			"[<name> <version> <sha256hex> <path>]...\n");
		return 1;
	}
	count = (size_t)(argc - 2) / 4;
	memset(&header, 0, sizeof(header));
	memcpy(header.magic, "IPREPO01", 8);
	header.version = 1;
	header.count = count;
	header.timestamp = (uint64_t)time(NULL);
	out = fopen(argv[1], "wb");
	if (!out) {
		fprintf(stderr, "mexi-pack: cannot create %s: %s\n", argv[1],
			strerror(errno));
		return 1;
	}
	if (write_all(out, &header, sizeof(header)) < 0) {
		fclose(out);
		return 1;
	}
	arg = 2;
	for (i = 0; i < count; i++) {
		struct pkgrepo_entry entry;

		memset(&entry, 0, sizeof(entry));
		if (copy_field(entry.name, sizeof(entry.name), argv[arg]) < 0 ||
		    copy_field(entry.version, sizeof(entry.version),
			       argv[arg + 1]) < 0 ||
		    parse_sha256(argv[arg + 2], entry.sha256) < 0 ||
		    copy_field(entry.path, sizeof(entry.path),
			       argv[arg + 3]) < 0) {
			fprintf(stderr, "mexi-pack: bad entry %s\n", argv[arg]);
			fclose(out);
			return 1;
		}
		if (write_all(out, &entry, sizeof(entry)) < 0) {
			fclose(out);
			return 1;
		}
		arg += 4;
	}
	if (fclose(out) != 0) {
		fprintf(stderr, "mexi-pack: write failed\n");
		return 1;
	}
	return 0;
}

int main(int argc, char **argv)
{
	if (argc >= 2 && !strcmp(argv[1], "pack"))
		return pack_command(argc - 1, argv + 1);
	if (argc >= 2 && !strcmp(argv[1], "meta"))
		return meta_command(argc - 1, argv + 1);
	fprintf(stderr, "usage: mexi-pack pack|meta ...\n");
	return 1;
}