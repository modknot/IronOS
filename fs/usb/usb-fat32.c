/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Read-only FAT32 view of a USB mass-storage LUN, mounted as /usb.
 * Uses the generic block device layer with BLOCK_DEV_USB.
 */

#include <kernel/block.h>
#include <kernel/errno.h>
#include <kernel/fs.h>
#include <kernel/mm.h>
#include <kernel/printk.h>
#include <kernel/string.h>
#include <kernel/types.h>
#include <kernel/usb.h>

struct usb_fat {
	u64 part_lba;
	u32 bps;
	u32 spc;
	u32 cluster_size;
	u32 fat_lba;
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
};

static struct usb_fat usbfs;
static int usbfs_ready;
static u8 secbuf[512] __attribute__((aligned(64)));

static u16 rd16(const u8 *p)
{
	return (u16)(p[0] | (p[1] << 8));
}

static u32 rd32(const u8 *p)
{
	return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) |
	       ((u32)p[3] << 24);
}

int usb_fat32_ready(void)
{
	return usbfs_ready;
}

static int usb_sect(u64 lba, void *buf)
{
	return block_dev_read(BLOCK_DEV_USB, lba, 1, buf);
}

static u32 usb_fat_next(u32 cluster)
{
	u32 fat_off = cluster * 4;
	u32 sec = usbfs.fat_lba + fat_off / 512;
	u32 off = fat_off % 512;

	if (usb_sect(sec, secbuf) < 0)
		return 0;
	return rd32(secbuf + off) & 0x0fffffff;
}

static int usb_read_cluster(u32 cluster, void *buf)
{
	u64 lba;

	if (cluster < 2 || cluster >= usbfs.clusters + 2)
		return -1;
	lba = (u64)usbfs.data_lba +
	      (u64)(cluster - 2) * usbfs.spc;
	return block_dev_read(BLOCK_DEV_USB, lba, usbfs.spc, buf);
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

static int short_name(const u8 *e, char *out, size_t max)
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

static struct inode *usb_make_inode(struct usb_node *node,
				    struct inode *parent);

static int usb_find_entry(struct usb_node *dir, const char *name,
			  u8 *out_ent)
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

static struct inode *usb_vfs_lookup(struct inode *dir, const char *name)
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
	node->cluster = (u32)rd16(ent + 26) |
			((u32)rd16(ent + 20) << 16);
	node->size = rd32(ent + 28);
	node->is_dir = (ent[11] & 0x10) != 0;
	if (node->is_dir)
		node->size = 0;
	inode = usb_make_inode(node, dir);
	if (!inode)
		kfree(node);
	return inode;
}

struct usb_dir_arg {
	int (*cb)(const char *name, void *arg);
	void *arg;
};

static int usb_vfs_readdir(struct inode *dir,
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

static ssize_t usb_vfs_read(struct inode *inode, void *buf, size_t count,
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
	if (cluster < 2 || cluster >= sb->clusters + 2)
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

static const struct inode_ops usb_fat_ops = {
	.lookup = usb_vfs_lookup,
	.readdir = usb_vfs_readdir,
	.read = usb_vfs_read,
};

static struct inode *usb_make_inode(struct usb_node *node,
				    struct inode *parent)
{
	struct inode *inode = kzalloc(sizeof(*inode));

	if (!inode)
		return NULL;
	inode->ino = 0x30000 + node->cluster;
	inode->mode = node->is_dir ? (S_IFDIR | 0555) : (S_IFREG | 0444);
	inode->size = node->size;
	inode->ops = &usb_fat_ops;
	inode->private = node;
	inode->parent = parent;
	strncpy(inode->label, "usb_t", sizeof(inode->label) - 1);
	return inode;
}

int usb_fat32_mount(void)
{
	u64 base = 0;
	u32 bps;
	u32 spc;
	u32 reserved;
	u32 nfats;
	u32 fatsz;
	u32 total;
	u32 rootclus;
	u32 data_sec;
	struct usb_node *rootnode;
	struct inode *root;
	int i;

	usbfs_ready = 0;
	if (!xhci_msc_ready())
		return -1;
	if (usb_sect(0, secbuf) < 0)
		return -1;
	if (secbuf[510] != 0x55 || secbuf[511] != 0xaa)
		return -1;
	for (i = 0; i < 4; i++) {
		u8 *p = secbuf + 446 + i * 16;
		u8 type = p[4];

		if (type == 0x0b || type == 0x0c) {
			base = rd32(p + 8);
			break;
		}
	}
	if (base && usb_sect(base, secbuf) < 0)
		return -1;
	bps = rd16(secbuf + 11);
	spc = secbuf[13];
	reserved = rd16(secbuf + 14);
	nfats = secbuf[16];
	fatsz = rd32(secbuf + 36);
	total = rd32(secbuf + 32);
	rootclus = rd32(secbuf + 44);
	if (bps != 512 || !spc || (spc & (spc - 1)) || !nfats ||
	    !fatsz || !total || rootclus < 2)
		return -1;
	usbfs.part_lba = base;
	usbfs.bps = bps;
	usbfs.spc = spc;
	usbfs.cluster_size = bps * spc;
	usbfs.fat_lba = (u32)(base + reserved);
	usbfs.data_lba = usbfs.fat_lba + nfats * fatsz;
	data_sec = usbfs.data_lba - (u32)base;
	if (total <= data_sec)
		return -1;
	usbfs.clusters = (total - data_sec) / spc;
	usbfs.root_cluster = rootclus;

	rootnode = kzalloc(sizeof(*rootnode));
	if (!rootnode)
		return -1;
	rootnode->sb = &usbfs;
	rootnode->cluster = rootclus;
	rootnode->is_dir = 1;
	strcpy(rootnode->name, "/");
	root = usb_make_inode(rootnode, ramfs_root());
	if (!root) {
		kfree(rootnode);
		return -1;
	}
	if (vfs_mount_dir("usb", root) < 0) {
		kfree(rootnode);
		kfree(root);
		return -1;
	}
	usbfs_ready = 1;
	printk("usb-fat32: mounted at /usb (%u clusters)\n",
	       (unsigned int)usbfs.clusters);
	return 0;
}