/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_IPKG_H
#define _IRONOS_IPKG_H

#include <kernel/types.h>

#define IPKG_VERSION 3
#define IPKG_VERSION_V2 2
#define IPKG_VERSION_LEGACY 1

#define IPKG_FILE_BIN 1
#define IPKG_FILE_LIB 2

struct ipkg_header {
	u8 magic[8];
	u32 version;
	u32 header_size;
	u64 file_count;
	u64 dependency_count;
	char package_name[64];
	char package_version[32];
	u64 payload_size;
} __attribute__((packed));

struct ipkg_record {
	u32 kind;
	u32 reserved;
	u64 size;
	u32 crc32;
	char name[64];
} __attribute__((packed));

struct ipkg_record_v2 {
	u32 kind;
	u32 reserved;
	u64 size;
	u32 crc32;
	char name[64];
} __attribute__((packed));

struct ipkg_dependency {
	char name[64];
	char version[32];
} __attribute__((packed));

struct ipkg_header_v2 {
	u8 magic[8];
	u32 version;
	u32 header_size;
	u64 file_count;
	char package_name[64];
	char package_version[32];
	u64 payload_size;
} __attribute__((packed));

struct ipkg_header_v1 {
	u8 magic[8];
	u32 version;
	u32 file_count;
	char package_name[64];
	char package_version[32];
	u32 payload_size;
} __attribute__((packed));

struct ipkg_record_v1 {
	u32 kind;
	u32 size;
	u32 crc32;
	char name[64];
} __attribute__((packed));

#endif /* _IRONOS_IPKG_H */
