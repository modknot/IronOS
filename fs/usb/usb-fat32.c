/* SPDX-License-Identifier: GPL-2.0 */
/*
 * FAT32 filesystem on a USB mass-storage LUN, mounted as /usb.  Short
 * 8.3 names only; cluster chains and directory entries are written through
 * the generic block layer using BLOCK_DEV_USB.
 */

#include <kernel/block.h>
#include <kernel/errno.h>
#include <kernel/fs.h>
#include <kernel/mm.h>
#include <kernel/printk.h>
#include <kernel/string.h>
#include <kernel/types.h>
#include <kernel/usb.h>
#include "usb-fat32-internal.h"


struct usb_fat usbfs;
int usbfs_ready;
u8 secbuf[512] __attribute__((aligned(64)));

u16 rd16(const u8 *p)
{
	return (u16)(p[0] | (p[1] << 8));
}

u32 rd32(const u8 *p)
{
	return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) |
	       ((u32)p[3] << 24);
}

void wr16(u8 *p, u16 v)
{
	p[0] = (u8)v;
	p[1] = (u8)(v >> 8);
}

void wr32(u8 *p, u32 v)
{
	p[0] = (u8)v;
	p[1] = (u8)(v >> 8);
	p[2] = (u8)(v >> 16);
	p[3] = (u8)(v >> 24);
}

int usb_fat32_ready(void)
{
	return usbfs_ready && xhci_msc_ready();
}

int usb_sect(u64 lba, void *buf)
{
	if (!usbfs_ready)
		return -ENODEV;
	return block_dev_read(BLOCK_DEV_USB, lba, 1, buf);
}

int usb_wsect(u64 lba, const void *buf)
{
	if (!usbfs_ready)
		return -ENODEV;
	return block_dev_write(BLOCK_DEV_USB, lba, 1, buf);
}

int usb_read_cluster(u32 cluster, void *buf)
{
	u64 lba;

	if (cluster < 2 || cluster >= usbfs.clusters + 2)
		return -EINVAL;
	lba = (u64)usbfs.data_lba + (u64)(cluster - 2) * usbfs.spc;
	return block_dev_read(BLOCK_DEV_USB, lba, usbfs.spc, buf);
}

static int usb_zero_cluster(u32 cluster)
{
	u64 lba = (u64)usbfs.data_lba + (u64)(cluster - 2) * usbfs.spc;
	u32 i;
	int ret;

	for (i = 0; i < usbfs.spc; i++) {
		memset(secbuf, 0, sizeof(secbuf));
		ret = usb_wsect(lba + i, secbuf);
		if (ret < 0)
			return ret;
	}
	return 0;
}

u32 usb_fat_next(u32 cluster)
{
	u32 fat_off = cluster * 4;
	u32 sec = usbfs.fat_lba + fat_off / 512;
	u32 off = fat_off % 512;

	if (usb_sect(sec, secbuf) < 0)
		return 0;
	return rd32(secbuf + off) & 0x0fffffff;
}

int usb_fat_set(u32 cluster, u32 value)
{
	u32 fat_off = cluster * 4;
	u32 sec_off = fat_off / 512;
	u32 off = fat_off % 512;
	u32 i;

	for (i = 0; i < usbfs.nfats; i++) {
		u64 sec = (u64)usbfs.fat_lba + (u64)i * usbfs.fatsz + sec_off;
		u32 old;

		if (usb_sect(sec, secbuf) < 0)
			return -EIO;
		old = rd32(secbuf + off) & 0xf0000000;
		wr32(secbuf + off, old | (value & 0x0fffffff));
		if (usb_wsect(sec, secbuf) < 0)
			return -EIO;
	}
	return 0;
}

u32 usb_alloc_cluster(void)
{
	u32 c;

	for (c = 2; c < usbfs.clusters + 2; c++) {
		u32 next = usb_fat_next(c);

		if (next == 0) {
			if (usb_fat_set(c, FAT32_EOC) < 0)
				return 0;
			if (usb_zero_cluster(c) < 0)
				return 0;
			return c;
		}
	}
	return 0;
}

void usb_free_chain(u32 cluster)
{
	u32 guard = 0;

	while (cluster >= 2 && cluster < usbfs.clusters + 2 &&
	       guard++ < usbfs.clusters) {
		u32 next = usb_fat_next(cluster);

		usb_fat_set(cluster, 0);
		if (next < 2 || next >= usbfs.clusters + 2)
			break;
		cluster = next;
	}
}

static int short_eq(const char *a, const char *b)
{
	while (*a && *b) {
		char ca = *a++;
		char cb = *b++;

		if (ca >= 'a' && ca <= 'z')
			ca -= 32;
		if (cb >= 'a' && cb <= 'z')
			cb -= 32;
		if (ca != cb)
			return 0;
	}
	return *a == *b;
}

int short_name(const u8 *e, char *out, size_t max)
{
	int i;
	int n = 0;
	int len = 8;

	for (i = 7; i >= 0 && e[i] == ' '; i--)
		len = i;
	for (i = 0; i < len && (size_t)n + 1 < max; i++)
		out[n++] = (char)e[i];
	len = 3;
	for (i = 2; i >= 0 && e[8 + i] == ' '; i--)
		len = i;
	if (len) {
		if ((size_t)n + 1 < max)
			out[n++] = '.';
		for (i = 0; i < len && (size_t)n + 1 < max; i++)
			out[n++] = (char)e[8 + i];
	}
	out[n] = 0;
	return n;
}

int make_short_name(const char *name, u8 out[11])
{
	const char *dot = 0;
	const char *p;
	size_t base_len, ext_len, i;

	if (!name || !name[0] || !strcmp(name, ".") || !strcmp(name, ".."))
		return -EINVAL;
	for (p = name; *p; p++) {
		if (*p == '.')
			dot = p;
		else if (*p == '/' || *p == '\\' || *p == ' ' || *p == ':')
			return -EINVAL;
	}
	base_len = dot ? (size_t)(dot - name) : strlen(name);
	ext_len = dot ? strlen(dot + 1) : 0;
	if (!base_len || base_len > 8 || ext_len > 3)
		return -ENAMETOOLONG;
	if (dot && (strchr(dot + 1, '.') || ext_len == 0))
		return -EINVAL;
	memset(out, ' ', 11);
	for (i = 0; i < base_len; i++) {
		unsigned char c = (unsigned char)name[i];

		if (c >= 'a' && c <= 'z')
			c -= 32;
		out[i] = c;
	}
	for (i = 0; i < ext_len; i++) {
		unsigned char c = (unsigned char)dot[1 + i];

		if (c >= 'a' && c <= 'z')
			c -= 32;
		out[8 + i] = c;
	}
	out[11] = 0;
	if (out[0] == 0xe5)
		out[0] = 0x05;
	return 0;
}

int usb_find_entry_ex(struct usb_node *dir, const char *name,
			     u8 *out_ent, u64 *ent_lba, u32 *ent_off)
{
	struct usb_fat *sb = dir->sb;
	u32 cluster = dir->cluster;
	u32 guard = 0;

	if (!dir->is_dir || !name || !name[0])
		return -1;
	while (cluster >= 2 && cluster < sb->clusters + 2 &&
	       guard++ < sb->clusters) {
		u32 i;
		u8 *cluster_buf;
		u32 next;

		cluster_buf = kzalloc(sb->cluster_size);
		if (!cluster_buf)
			return -1;
		if (usb_read_cluster(cluster, cluster_buf) < 0) {
			kfree(cluster_buf);
			return -1;
		}
		for (i = 0; i < sb->cluster_size; i += 32) {
			u8 *e = cluster_buf + i;
			char shortbuf[16];

			if (e[0] == 0)
				break;
			if (e[0] == 0xe5 || (e[11] & 0x08) ||
			    (e[11] & 0x0f) == 0x0f)
				continue;
			short_name(e, shortbuf, sizeof(shortbuf));
			if (short_eq(shortbuf, name)) {
				memcpy(out_ent, e, 32);
				if (ent_lba)
					*ent_lba = (u64)sb->data_lba +
						(u64)(cluster - 2) * sb->spc +
						i / 512;
				if (ent_off)
					*ent_off = i % 512;
				kfree(cluster_buf);
				return 0;
			}
		}
		next = usb_fat_next(cluster);
		kfree(cluster_buf);
		if (next < 2 || next >= sb->clusters + 2)
			break;
		cluster = next;
	}
	return -1;
}

int usb_find_entry(struct usb_node *dir, const char *name, u8 *out_ent)
{
	return usb_find_entry_ex(dir, name, out_ent, 0, 0);
}

struct inode *usb_vfs_lookup(struct inode *dir, const char *name)
{
	struct usb_node *d = dir->private;
	struct usb_node *node;
	u8 ent[32];
	char shortbuf[16];
	struct inode *inode;

	if (!d || !d->is_dir)
		return NULL;
	if (usb_find_entry(d, name, ent) < 0)
		return NULL;
	node = kzalloc(sizeof(*node));
	if (!node)
		return NULL;
	node->sb = d->sb;
	short_name(ent, shortbuf, sizeof(shortbuf));
	strncpy(node->name, shortbuf, sizeof(node->name) - 1);
	node->cluster = (u32)rd16(ent + 26) | ((u32)rd16(ent + 20) << 16);
	node->size = rd32(ent + 28);
	node->is_dir = (ent[11] & 0x10) != 0;
	if (node->is_dir)
		node->size = 0;
	inode = usb_make_inode(node, dir);
	if (!inode)
		kfree(node);
	return inode;
}

int usb_vfs_readdir(struct inode *dir,
			   int (*cb)(const char *name, void *arg), void *arg)
{
	struct usb_node *d = dir->private;
	struct usb_fat *sb;
	u32 cluster;
	u32 guard = 0;
	u8 *cluster_buf;
	int rc = 0;

	if (!d || !d->is_dir)
		return -ENOTDIR;
	sb = d->sb;
	cluster = d->cluster;
	cluster_buf = kzalloc(sb->cluster_size);
	if (!cluster_buf)
		return -ENOMEM;
	while (cluster >= 2 && cluster < sb->clusters + 2 &&
	       guard++ < sb->clusters) {
		u32 i;
		u32 next;

		if (usb_read_cluster(cluster, cluster_buf) < 0) {
			rc = -EIO;
			break;
		}
		for (i = 0; i < sb->cluster_size; i += 32) {
			u8 *e = cluster_buf + i;
			char shortbuf[16];

			if (e[0] == 0)
				goto done;
			if (e[0] == 0xe5 || (e[11] & 0x08) ||
			    (e[11] & 0x0f) == 0x0f)
				continue;
			short_name(e, shortbuf, sizeof(shortbuf));
			if (!shortbuf[0] || !strcmp(shortbuf, ".") ||
			    !strcmp(shortbuf, ".."))
				continue;
			if (cb(shortbuf, arg) < 0)
				goto done;
		}
		next = usb_fat_next(cluster);
		if (next < 2 || next >= sb->clusters + 2)
			break;
		cluster = next;
	}
done:
	kfree(cluster_buf);
	return rc;
}

ssize_t usb_vfs_read(struct inode *inode, void *buf, size_t count,
			    u64 pos)
{
	struct usb_node *node = inode->private;
	struct usb_fat *sb;
	u32 cluster;
	u32 cluster_index;
	u32 skip;
	u8 *cluster_buf;
	size_t done = 0;

	if (!node || node->is_dir)
		return -EISDIR;
	if (pos >= node->size)
		return 0;
	if (count > node->size - pos)
		count = (size_t)(node->size - pos);
	sb = node->sb;
	cluster = node->cluster;
	cluster_index = (u32)(pos / sb->cluster_size);
	skip = (u32)(pos % sb->cluster_size);
	while (cluster_index-- && cluster >= 2 &&
	       cluster < sb->clusters + 2)
		cluster = usb_fat_next(cluster);
	if (count && (cluster < 2 || cluster >= sb->clusters + 2))
		return -EIO;
	cluster_buf = kzalloc(sb->cluster_size);
	if (!cluster_buf)
		return -ENOMEM;
	while (done < count && cluster >= 2 && cluster < sb->clusters + 2) {
		size_t chunk;

		if (usb_read_cluster(cluster, cluster_buf) < 0) {
			kfree(cluster_buf);
			return done ? (ssize_t)done : -EIO;
		}
		chunk = sb->cluster_size - skip;
		if (chunk > count - done)
			chunk = count - done;
		memcpy((u8 *)buf + done, cluster_buf + skip, chunk);
		done += chunk;
		skip = 0;
		if (done < count)
			cluster = usb_fat_next(cluster);
	}
	kfree(cluster_buf);
	return (ssize_t)done;
}
