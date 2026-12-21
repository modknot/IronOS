/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_EXFAT_PRIV_H
#define _IRONOS_EXFAT_PRIV_H

#include <kernel/block.h>
#include <kernel/errno.h>
#include <kernel/exfat.h>
#include <kernel/fs.h>
#include <kernel/mm.h>
#include <kernel/partition.h>
#include <kernel/printk.h>
#include <kernel/rtc.h>
#include <kernel/string.h>
#include <kernel/types.h>

#define EXFAT_ATTR_DIR 0x10
#define EXFAT_ENTRY_END 0x00
#define EXFAT_ENTRY_BITMAP 0x81
#define EXFAT_ENTRY_UPCASE 0x82
#define EXFAT_ENTRY_FILE 0x85
#define EXFAT_ENTRY_STREAM 0xC0
#define EXFAT_ENTRY_NAME 0xC1
#define EXFAT_ENTRY_USED 0x80
#define EXFAT_EOC 0xffffffffU

struct exfat_node {
	u32 dir_cluster;
	u32 entry_slot;
	u32 first_cluster;
	u32 dir_flags;
	u64 size;
	u16 name_len;
	u16 name_utf16[256];
	u8 flags;
	u8 attr;
	char name[NAME_MAX + 1];
};

struct exfat_dirent {
	u32 entry_slot;
	u32 first_cluster;
	u32 dir_flags;
	u64 size;
	u16 name_len;
	u16 name_utf16[256];
	u8 flags;
	u8 attr;
	char name[NAME_MAX + 1];
};

extern struct exfat_info exfat_info;
extern int exfat_mounted;
extern u8 exfat_io_sector[BLOCK_SECTOR_SIZE];

int exfat_read_sector(u64 lba, u8 *buf);
int exfat_write_sector(u64 lba, const u8 *buf);
u64 exfat_cluster_lba(u32 cluster);
int exfat_fat_get(u32 cluster, u32 *next);
int exfat_fat_set(u32 cluster, u32 value);
int exfat_get_cluster(u32 first, int contiguous, u32 index, u32 *out);
u32 exfat_cluster_size(void);
u32 exfat_alloc_cluster(void);
int exfat_zero_cluster(u32 cluster);
void exfat_free_chain(u32 first, int contiguous, u64 size);
int exfat_chain_next(u32 first, u32 index, u32 *cluster, u32 *next);
int exfat_chain_append(u32 first, int *contiguous, u32 *new_cluster);
int exfat_read_chain(u32 first, int contiguous, u64 offset, void *buf,
		     u32 len);
int exfat_write_chain(u32 first, u64 offset, const void *buf, u32 len);
int exfat_ensure_chain(struct exfat_node *node);

int exfat_dir_lookup(u32 dir_cluster, u32 dir_flags, const char *name,
		     struct exfat_dirent *out);
int exfat_dir_iterate(u32 dir_cluster, u32 dir_flags,
		      int (*cb)(const char *name, u64 size, u8 attr, void *arg),
		      void *arg);
int exfat_dir_create(u32 dir_cluster, u32 dir_flags, const char *name,
		     u8 attr, struct exfat_dirent *out);
int exfat_dir_unlink(u32 dir_cluster, u32 dir_flags, const char *name,
		     int remove_dir);
int exfat_dir_rename(u32 old_cluster, u32 old_flags, const char *old_name,
		     u32 new_cluster, u32 new_flags, const char *new_name);
int exfat_encode_name(const char *utf8, u16 *out, u16 *len);
void exfat_decode_name(const u16 *utf16, u16 len, char *out, u32 outlen);
int exfat_update_entry(u32 dir_cluster, u32 dir_flags, u32 slot,
		       u32 first_cluster, u64 size, u8 flags);
int exfat_update_first(u32 dir_cluster, u32 dir_flags, u32 slot,
		       u32 first_cluster, u8 flags);
int exfat_dir_read_raw(u32 dir_cluster, int dir_flags, u32 slot, u8 out[32]);
int exfat_dir_write_raw(u32 dir_cluster, int dir_flags, u32 slot,
			const u8 in[32]);
int exfat_dir_slot_count(u32 dir_cluster, int dir_flags, u32 *slots);
u16 exfat_hash_name(const u16 *name, u16 len);
int exfat_name_eq_utf8(const u16 *u16name, u16 len, const char *utf8);
u16 exfat_upcase_char(u16 c);
u32 exfat_timestamp(u16 *time_out, u8 *tz_out);
u16 exfat_entry_set_checksum(const u8 *set, int entries);

#endif /* _IRONOS_EXFAT_PRIV_H */
