/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_NTFS_PRIV_H
#define _IRONOS_NTFS_PRIV_H

#include <kernel/ntfs.h>
#include <kernel/types.h>
#include <kernel/wal.h>

#define NTFS_ATTR_END		0xffffffff
#define NTFS_ATTR_DATA		0x80
#define NTFS_ATTR_INDEX_ROOT	0x90
#define NTFS_ATTR_INDEX_ALLOC	0xa0
#define NTFS_ATTR_BITMAP	0xb0

#define NTFS_FILE_DIR		0x0002
#define NTFS_NAME_DIR		0x10000000

#define NTFS_RUN_MAX		32
#define NTFS_NAME_MAX		255
/* 255 UTF-16 code units can expand to 3 UTF-8 bytes each. */
#define NTFS_NAME_UTF8_MAX	(NTFS_NAME_MAX * 3)

struct ntfs_run {
	u64 vcn;
	u64 lcn;
	u64 len;
	int sparse;
};

struct ntfs_volume {
	u64 part_lba;
	u32 bytes_per_sector;
	u32 sectors_per_cluster;
	u32 cluster_size;
	u32 record_size;
	u32 index_size;
	u64 total_sectors;
	u64 mft_lcn;
	u64 mft_size;
	int mft_nruns;
	struct ntfs_run mft_runs[NTFS_RUN_MAX];
	struct wal_volume wal;
	int ready;
};

extern u8 ntfs_record_buf[65536];
extern u8 ntfs_cluster_buf[65536];
extern u8 ntfs_index_buf[65536];

u16 get_le16(const void *p);
u32 get_le32(const void *p);
u64 get_le64(const void *p);
u64 get_le(const u8 *p, int n);
s64 get_signed(const u8 *p, int n);
int run_map(const struct ntfs_run *runs, int nruns, u64 vcn,
	    u64 *lcn, int *sparse);
int run_read(const struct ntfs_volume *vol, const struct ntfs_run *runs,
	     int nruns, u64 vcn, u32 off, void *buf, u32 len);
int run_write(const struct ntfs_volume *vol, const struct ntfs_run *runs,
	      int nruns, u64 vcn, u32 off, const void *buf, u32 len);
int parse_runs(const u8 *attr, u32 attr_len, struct ntfs_run *runs, int max);
int fixup_record(u8 *rec, u32 size);
u32 find_attr(const u8 *rec, u32 record_size, u32 type, int named);
int record_info(const struct ntfs_volume *vol, const u8 *rec,
		int *is_dir, u64 *size);
int read_record(struct ntfs_volume *vol, u64 record, u8 **out);
void utf16_name(const u8 *src, int chars, char *out, int max);
int name_equal(const char *a, const char *b);
int ntfs_tx_begin(struct ntfs_volume *vol);
int ntfs_tx_end(struct ntfs_volume *vol, int tx, int status);
int ntfs_write_record(struct ntfs_volume *vol, u64 record, u8 *rec);
int ntfs_alloc_record(struct ntfs_volume *vol, u64 *out_record);
int ntfs_free_record(struct ntfs_volume *vol, u64 record);
int ntfs_index_insert(struct ntfs_volume *vol, u64 dir_record, u64 record,
		      u16 seq, const char *name, u64 size, int is_dir);
int ntfs_index_remove(struct ntfs_volume *vol, u64 dir_record,
		      const char *name, int *found_record);
int ntfs_create(struct ntfs_volume *vol, u64 dir_record, const char *name,
		int is_dir, u64 *out_record);
int ntfs_unlink(struct ntfs_volume *vol, u64 dir_record, const char *name);
int ntfs_rename(struct ntfs_volume *vol, u64 old_dir, const char *old_name,
		u64 new_dir, const char *new_name);

#endif /* _IRONOS_NTFS_PRIV_H */
