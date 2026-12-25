/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_PKGRREPO_H
#define _IRONOS_PKGRREPO_H

#ifdef __cplusplus
extern "C" {
#endif

#include <ironos/io/types.h>

#define PKGREPO_CONFIG_PATH "/iron/cfg/ironos-repo.bin"
#define PKGREPO_METADATA_PATH "/iron/work/ironos-repo.meta"
#define PKGREPO_CACHE_PATH "/iron/cfg/ironos-repo.meta"
#define PKGREPO_CACHE_ALT_PATH "/iron/cfg/ironos-repo-%u.meta"
#define PKGREPO_URL_MAX 512
#define PKGREPO_ENTRY_PATH_MAX 384
#define PKGREPO_MAX_REPOS 4
#define PKGREPO_MAX_KEYS 2

struct pkgrepo_slot {
	char base_url[PKGREPO_URL_MAX];
	u8 public_key[32];
	u8 public_key2[32];
	u32 key_count;
	u64 last_timestamp;
} __attribute__((packed));

struct pkgrepo_config {
	u8 magic[8];
	u32 version;
	u32 count;
	struct pkgrepo_slot slots[PKGREPO_MAX_REPOS];
} __attribute__((packed));

struct pkgrepo_slot_v2 {
	char base_url[PKGREPO_URL_MAX];
	u8 public_key[32];
} __attribute__((packed));

struct pkgrepo_config_v2 {
	u8 magic[8];
	u32 version;
	u32 count;
	struct pkgrepo_slot_v2 slots[PKGREPO_MAX_REPOS];
} __attribute__((packed));

struct pkgrepo_entry {
	char name[64];
	char version[32];
	u8 sha256[32];
	char path[PKGREPO_ENTRY_PATH_MAX];
} __attribute__((packed));

struct pkgrepo_metadata {
	u8 magic[8];
	u32 version;
	u64 count;
	u64 timestamp;
	struct pkgrepo_entry entries[];
} __attribute__((packed));

struct pkgrepo_metadata_header {
	u8 magic[8];
	u32 version;
	u64 count;
	u64 timestamp;
} __attribute__((packed));

#ifdef __cplusplus
}
#endif

#endif /* _IRONOS_PKGRREPO_H */