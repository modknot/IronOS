/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_EXT2_INTERNAL_H
#define _IRONOS_EXT2_INTERNAL_H

#include <kernel/block.h>
#include <kernel/errno.h>
#include <kernel/ext2.h>
#include <kernel/fs.h>
#include <kernel/mm.h>
#include <kernel/partition.h>
#include <kernel/printk.h>
#include <kernel/security.h>
#include <kernel/string.h>
#include <kernel/types.h>
#include <kernel/wal.h>

#define EXT2_SUPER_MAGIC 0xef53
#define EXT2_ROOT_INO 2
#define EXT2_INODE_BYTES_MAX 256
#define EXT2_FEATURE_COMPAT_HAS_JOURNAL 0x0004
#define EXT2_FEATURE_COMPAT_EXT_ATTR 0x0008
#define EXT2_FEATURE_INCOMPAT_FILETYPE 0x0002
#define EXT2_FEATURE_INCOMPAT_EXTENTS 0x0040
#define EXT2_FEATURE_INCOMPAT_64BIT 0x0080
#define EXT2_XATTR_MAGIC 0xea020000U
#define EXT2_XATTR_INDEX_SECURITY 6
#define EXT2_XATTR_HEADER_SIZE 32

struct ext2_volume {
	struct wal_volume wal;
	u64 start_lba;
	u64 sectors;
	u32 block_size;
	u32 blocks_count;
	u32 inodes_count;
	u32 first_data_block;
	u32 blocks_per_group;
	u32 inodes_per_group;
	u32 group_count;
	u16 inode_size;
	u32 feature_compat;
	u32 feature_incompat;
	u32 feature_ro_compat;
};

struct ext2_node {
	struct ext2_volume *volume;
	u32 ino;
	u32 size;
	u32 blocks[15];
	u32 file_acl;
	u16 mode;
	u32 uid;
	u32 gid;
};

extern struct ext2_volume volumes[PART_MAX];
extern u32 volume_count;

int ext2_tx_begin(struct ext2_volume *vol);
int ext2_tx_end(struct ext2_volume *vol, int transaction, int status);
u16 ext2_get16(const u8 *p);
u32 ext2_get32(const u8 *p);
void ext2_put16(u8 *p, u16 value);
void ext2_put32(u8 *p, u32 value);
int ext2_read_bytes(struct ext2_volume *vol, u64 offset, void *buffer,
		    size_t length);
int ext2_write_bytes(struct ext2_volume *vol, u64 offset,
		     const void *buffer, size_t length);
int ext2_read_inode(struct ext2_volume *vol, u32 ino, u8 *raw);
int ext2_write_inode(struct ext2_volume *vol, u32 ino, const u8 *raw);
int ext2_inode_load(struct ext2_volume *vol, u32 ino,
		    struct ext2_node *node, u8 *raw);
int ext2_xattr_find(struct ext2_volume *vol, u32 block_no,
		    const char *name, u8 **block_out, u8 **entry_out);
void ext2_load_label(struct ext2_volume *vol, u32 file_acl,
		     char *label, size_t label_size);
int ext2_map_block(struct ext2_node *node, u32 logical, u32 *physical);
ssize_t ext2_read_node(struct ext2_node *node, void *buffer,
		       size_t count, u64 position);
int ext2_alloc_block(struct ext2_volume *vol, u32 *block_out);
int ext2_alloc_inode(struct ext2_volume *vol, int directory, u32 *ino_out);
int ext2_free_block(struct ext2_volume *vol, u32 block);
int ext2_free_inode(struct ext2_volume *vol, u32 ino, int directory);
int ext2_set_label(struct inode *inode, const char *label);
struct inode *ext2_lookup(struct inode *dir, const char *name);
int ext2_readdir(struct inode *dir,
		 int (*callback)(const char *name, void *arg), void *arg);
ssize_t ext2_read(struct inode *inode, void *buffer, size_t count, u64 position);
ssize_t ext2_write(struct inode *inode, const void *buffer, size_t count,
		   u64 position);
int ext2_setattr(struct inode *inode, u16 mode, u32 uid, u32 gid);
int ext2_truncate(struct inode *inode, u64 size);
struct inode *ext2_create(struct inode *dir, const char *name);
struct inode *ext2_mkdir(struct inode *dir, const char *name);
struct inode *ext2_symlink(struct inode *dir, const char *name,
			   const char *target);
ssize_t ext2_readlink(struct inode *inode, char *buf, size_t size);
int ext2_unlink(struct inode *dir, const char *name);
int ext2_rename(struct inode *old_dir, const char *old_name,
		struct inode *new_dir, const char *new_name);
struct inode *ext2_make_inode(struct ext2_volume *vol, u32 ino,
			      struct inode *parent);
int ext2_open_volume(struct ext2_volume *vol,
		     const struct partition_info *part);

#endif /* _IRONOS_EXT2_INTERNAL_H */
