/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_MEXI_H
#define _IRONOS_MEXI_H

#ifdef __cplusplus
extern "C" {
#endif

#include <ironos/io/types.h>

#define MEXI_VERSION 3
#define MEXI_VERSION_V2 2
#define MEXI_VERSION_LEGACY 1

#define MEXI_FILE_APP 1
#define MEXI_FILE_LIB 2

struct mexi_header {
	u8 magic[8];
	u32 version;
	u32 header_size;
	u64 file_count;
	u64 dependency_count;
	char package_name[64];
	char package_version[32];
	u64 payload_size;
} __attribute__((packed));

struct mexi_record {
	u32 kind;
	u32 reserved;
	u64 size;
	u32 crc32;
	char name[64];
} __attribute__((packed));

struct mexi_record_v2 {
	u32 kind;
	u32 reserved;
	u64 size;
	u32 crc32;
	char name[64];
} __attribute__((packed));

struct mexi_dependency {
	char name[64];
	char version[32];
} __attribute__((packed));

#define MEXI_ARCHIVE_DEPS_MAX 16

struct mexi_archive_info {
	char name[64];
	char version[32];
	u32 dependency_count;
	struct mexi_dependency dependencies[MEXI_ARCHIVE_DEPS_MAX];
};

int mexi_archive_info(const char *path, struct mexi_archive_info *out);
int mexi_install_file(const char *path);

struct mexi_header_v2 {
	u8 magic[8];
	u32 version;
	u32 header_size;
	u64 file_count;
	char package_name[64];
	char package_version[32];
	u64 payload_size;
} __attribute__((packed));

struct mexi_header_v1 {
	u8 magic[8];
	u32 version;
	u32 file_count;
	char package_name[64];
	char package_version[32];
	u32 payload_size;
} __attribute__((packed));

struct mexi_record_v1 {
	u32 kind;
	u32 size;
	u32 crc32;
	char name[64];
} __attribute__((packed));

#ifdef __cplusplus
}
#endif

#endif /* _IRONOS_MEXI_H */
