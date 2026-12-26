/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _USB_FAT32_INTERNAL_H
#define _USB_FAT32_INTERNAL_H

#include <kernel/fs.h>
#include <kernel/types.h>

#define FAT32_EOC 0x0fffffffu

struct usb_fat {
	u64 part_lba;
	u32 bps;
	u32 spc;
	u32 cluster_size;
	u32 fat_lba;
	u32 fatsz;
	u32 nfats;
	u32 data_lba;
	u32 root_cluster;
	u32 clusters;
};

struct usb_node {
	struct usb_fat *sb;
	u32 cluster;
	u64 size;
	int is_dir;
	char name[NAME_MAX + 1];
	u64 ent_lba;
	u32 ent_off;
};

extern struct usb_fat usbfs;
extern int usbfs_ready;
extern u8 secbuf[512];

u16 rd16(const u8 *p);
u32 rd32(const u8 *p);
void wr16(u8 *p, u16 v);
void wr32(u8 *p, u32 v);
int usb_fat32_ready(void);
int usb_sect(u64 lba, void *buf);
int usb_wsect(u64 lba, const void *buf);
int usb_read_cluster(u32 cluster, void *buf);
u32 usb_fat_next(u32 cluster);
int usb_fat_set(u32 cluster, u32 value);
u32 usb_alloc_cluster(void);
void usb_free_chain(u32 cluster);
int short_name(const u8 *e, char *out, size_t max);
int make_short_name(const char *name, u8 out[11]);
struct inode *usb_make_inode(struct usb_node *node, struct inode *parent);
int usb_find_entry_ex(struct usb_node *dir, const char *name, u8 *out_ent,
		      u64 *ent_lba, u32 *ent_off);
int usb_find_entry(struct usb_node *dir, const char *name, u8 *out_ent);
struct inode *usb_vfs_lookup(struct inode *dir, const char *name);
int usb_vfs_readdir(struct inode *dir, int (*cb)(const char *name, void *arg),
		    void *arg);
ssize_t usb_vfs_read(struct inode *inode, void *buf, size_t count, u64 pos);

#endif
