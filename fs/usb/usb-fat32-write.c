/* SPDX-License-Identifier: GPL-2.0 */
#include "usb-fat32-internal.h"
#include <kernel/block.h>
#include <kernel/errno.h>
#include <kernel/fs.h>
#include <kernel/mm.h>
#include <kernel/printk.h>
#include <kernel/string.h>
#include <kernel/types.h>
#include <kernel/usb.h>

static int usb_update_entry(struct usb_node *node)
{
	u8 sec[512];
	u8 *e;

	if (!node || !node->ent_lba)
		return 0;
	if (usb_sect(node->ent_lba, sec) < 0)
		return -EIO;
	e = sec + node->ent_off;
	wr16(e + 20, (u16)(node->cluster >> 16));
	wr16(e + 26, (u16)(node->cluster & 0xffff));
	wr32(e + 28, (u32)node->size);
	if (usb_wsect(node->ent_lba, sec) < 0)
		return -EIO;
	return 0;
}

static int usb_extend_to(struct usb_node *node, u32 need_clusters)
{
	struct usb_fat *sb = node->sb;
	u32 cluster = node->cluster;
	u32 count = 0;
	u32 last = 0;

	while (cluster >= 2 && cluster < sb->clusters + 2) {
		count++;
		last = cluster;
		cluster = usb_fat_next(cluster);
	}
	if (!count) {
		u32 first = usb_alloc_cluster();

		if (!first)
			return -ENOSPC;
		node->cluster = first;
		if (node->size && usb_update_entry(node) < 0)
			return -EIO;
		last = first;
		count = 1;
	}
	while (count < need_clusters) {
		u32 fresh = usb_alloc_cluster();

		if (!fresh)
			return -ENOSPC;
		if (usb_fat_set(last, fresh) < 0)
			return -EIO;
		last = fresh;
		count++;
	}
	return 0;
}

static ssize_t usb_vfs_write(struct inode *inode, const void *buf,
			     size_t count, u64 pos)
{
	struct usb_node *node = inode->private;
	struct usb_fat *sb;
	const u8 *src = buf;
	u8 *cluster_buf;
	u64 end = pos + count;
	u32 need;
	u32 cluster;
	u32 index;
	u32 skip;
	size_t done = 0;
	int ret;

	if (!node || node->is_dir)
		return -EISDIR;
	if (!usb_fat32_ready())
		return -ENODEV;
	if (!count)
		return 0;
	if (end > 0xffffffffULL)
		return -EFBIG;
	sb = node->sb;
	need = (u32)((end + sb->cluster_size - 1) / sb->cluster_size);
	ret = usb_extend_to(node, need);
	if (ret < 0)
		return ret;
	cluster = node->cluster;
	index = (u32)(pos / sb->cluster_size);
	skip = (u32)(pos % sb->cluster_size);
	while (index--)
		cluster = usb_fat_next(cluster);
	if (cluster < 2 || cluster >= sb->clusters + 2)
		return -EIO;
	cluster_buf = kzalloc(sb->cluster_size);
	if (!cluster_buf)
		return -ENOMEM;
	while (done < count) {
		size_t chunk = sb->cluster_size - skip;

		if (chunk > count - done)
			chunk = count - done;
		if (usb_read_cluster(cluster, cluster_buf) < 0) {
			ret = -EIO;
			goto out;
		}
		memcpy(cluster_buf + skip, src + done, chunk);
		{
			u64 lba = (u64)sb->data_lba +
				  (u64)(cluster - 2) * sb->spc;

			if (block_dev_write(BLOCK_DEV_USB, lba, sb->spc,
					    cluster_buf) < 0) {
				ret = -EIO;
				goto out;
			}
		}
		done += chunk;
		skip = 0;
		if (done < count)
			cluster = usb_fat_next(cluster);
	}
	if (end > node->size) {
		node->size = end;
		if (end > inode->size)
			inode->size = end;
	}
	ret = usb_update_entry(node);
out:
	kfree(cluster_buf);
	return ret < 0 ? ret : (ssize_t)done;
}

static int usb_vfs_truncate(struct inode *inode, u64 size)
{
	struct usb_node *node = inode->private;
	u8 *cluster_buf;
	struct usb_fat *sb;
	u64 old;

	if (!node || node->is_dir)
		return -EISDIR;
	if (!usb_fat32_ready())
		return -ENODEV;
	if (size > 0xffffffffULL)
		return -EFBIG;
	sb = node->sb;
	old = node->size;
	if (size == 0) {
		u32 start = node->cluster;

		node->cluster = 0;
		node->size = 0;
		inode->size = 0;
		if (start >= 2)
			usb_free_chain(start);
		return usb_update_entry(node);
	}
	if (size > old) {
		u32 old_clusters = (u32)((old + sb->cluster_size - 1) /
					 sb->cluster_size);
		u32 new_clusters = (u32)((size + sb->cluster_size - 1) /
					 sb->cluster_size);
		u32 cluster;
		u32 index;
		int ret;

		if (old && (old % sb->cluster_size)) {
			size_t off = (size_t)(old % sb->cluster_size);
			size_t zero = sb->cluster_size - off;

			if (zero > size - old)
				zero = (size_t)(size - old);
			cluster_buf = kzalloc(sb->cluster_size);
			if (!cluster_buf)
				return -ENOMEM;
			cluster = node->cluster;
			index = (u32)(old / sb->cluster_size);
			while (index--)
				cluster = usb_fat_next(cluster);
			if (usb_read_cluster(cluster, cluster_buf) < 0) {
				kfree(cluster_buf);
				return -EIO;
			}
			memset(cluster_buf + off, 0, zero);
			ret = block_dev_write(BLOCK_DEV_USB,
					      (u64)sb->data_lba +
					      (u64)(cluster - 2) * sb->spc,
					      sb->spc, cluster_buf);
			kfree(cluster_buf);
			if (ret < 0)
				return -EIO;
		}
		(void)old_clusters;
		if (usb_extend_to(node, new_clusters) < 0)
			return -ENOSPC;
		node->size = size;
		inode->size = size;
		return usb_update_entry(node);
	}
	node->size = size;
	inode->size = size;
	return usb_update_entry(node);
}

static int usb_dir_alloc_entry(struct usb_node *dir, u8 *ent,
			       struct usb_node *created, u64 *lba_out,
			       u32 *off_out)
{
	struct usb_fat *sb = dir->sb;
	u32 cluster = dir->cluster;
	u32 prev = 0;
	u32 guard = 0;
	u8 *cluster_buf;
	int ret = -ENOSPC;

	if (!usb_fat32_ready())
		return -ENODEV;
	cluster_buf = kzalloc(sb->cluster_size);
	if (!cluster_buf)
		return -ENOMEM;
	while (cluster >= 2 && cluster < sb->clusters + 2 &&
	       guard++ < sb->clusters) {
		u32 i;

		if (usb_read_cluster(cluster, cluster_buf) < 0) {
			ret = -EIO;
			break;
		}
		for (i = 0; i < sb->cluster_size; i += 32) {
			u8 *e = cluster_buf + i;

			if (e[0] == 0 || e[0] == 0xe5) {
				memcpy(e, ent, 32);
				if (block_dev_write(BLOCK_DEV_USB,
						    (u64)sb->data_lba +
						    (u64)(cluster - 2) * sb->spc,
						    sb->spc, cluster_buf) < 0) {
					ret = -EIO;
					goto out;
				}
				if (lba_out)
					*lba_out = (u64)sb->data_lba +
						   (u64)(cluster - 2) * sb->spc +
						   i / 512;
				if (off_out)
					*off_out = i % 512;
				if (created) {
					created->cluster =
						(u32)rd16(ent + 26) |
						((u32)rd16(ent + 20) << 16);
					created->ent_lba = lba_out ? *lba_out : 0;
					created->ent_off = off_out ? *off_out : 0;
				}
				ret = 0;
				goto out;
			}
		}
		prev = cluster;
		cluster = usb_fat_next(cluster);
		if (cluster >= 2 && cluster < sb->clusters + 2)
			continue;
		if (cluster != FAT32_EOC && cluster != 0)
			break;
		/* append a fresh directory cluster */
		cluster = usb_alloc_cluster();
		if (!cluster) {
			ret = -ENOSPC;
			goto out;
		}
		if (usb_fat_set(prev, cluster) < 0) {
			ret = -EIO;
			goto out;
		}
		memset(cluster_buf, 0, sb->cluster_size);
		memcpy(cluster_buf, ent, 32);
		if (block_dev_write(BLOCK_DEV_USB,
				    (u64)sb->data_lba +
				    (u64)(cluster - 2) * sb->spc,
				    sb->spc, cluster_buf) < 0) {
			ret = -EIO;
			goto out;
		}
		if (lba_out)
			*lba_out = (u64)sb->data_lba +
				   (u64)(cluster - 2) * sb->spc;
		if (off_out)
			*off_out = 0;
		if (created) {
			created->cluster = (u32)rd16(ent + 26) |
				((u32)rd16(ent + 20) << 16);
			created->ent_lba = lba_out ? *lba_out : 0;
			created->ent_off = 0;
		}
		ret = 0;
		goto out;
	}
out:
	kfree(cluster_buf);
	return ret;
}

static struct inode *usb_create_common(struct inode *dir, const char *name,
				       int is_dir)
{
	struct usb_node *d = dir->private;
	struct usb_node *node;
	struct inode *inode;
	u8 ent[32];
	u8 shortn[12];
	u64 ent_lba = 0;
	u32 ent_off = 0;
	u32 cluster = 0;
	int ret;

	if (!d || !d->is_dir)
		return NULL;
	if (!usb_fat32_ready())
		return NULL;
	ret = make_short_name(name, shortn);
	if (ret < 0)
		return NULL;
	if (usb_find_entry(d, name, ent) == 0)
		return NULL;
	memset(ent, 0, sizeof(ent));
	memcpy(ent, shortn, 11);
	ent[11] = is_dir ? 0x10 : 0x20;
	if (!is_dir) {
		wr16(ent + 20, 0);
		wr16(ent + 26, 0);
		wr32(ent + 28, 0);
	} else {
		u8 *cluster_buf;

		cluster = usb_alloc_cluster();
		if (!cluster)
			return NULL;
		cluster_buf = kzalloc(d->sb->cluster_size);
		if (!cluster_buf) {
			usb_free_chain(cluster);
			return NULL;
		}
		memset(cluster_buf, 0, d->sb->cluster_size);
		memcpy(cluster_buf, ".          ", 11);
		cluster_buf[11] = 0x10;
		wr16(cluster_buf + 20, (u16)(cluster >> 16));
		wr16(cluster_buf + 26, (u16)cluster);
		memcpy(cluster_buf + 32, "..         ", 11);
		cluster_buf[32 + 11] = 0x10;
		wr16(cluster_buf + 32 + 20, (u16)(d->cluster >> 16));
		wr16(cluster_buf + 32 + 26, (u16)d->cluster);
		if (block_dev_write(BLOCK_DEV_USB,
				    (u64)d->sb->data_lba +
				    (u64)(cluster - 2) * d->sb->spc,
				    d->sb->spc, cluster_buf) < 0) {
			kfree(cluster_buf);
			usb_free_chain(cluster);
			return NULL;
		}
		kfree(cluster_buf);
		wr16(ent + 20, (u16)(cluster >> 16));
		wr16(ent + 26, (u16)cluster);
	}
	node = kzalloc(sizeof(*node));
	if (!node) {
		if (cluster)
			usb_free_chain(cluster);
		return NULL;
	}
	ret = usb_dir_alloc_entry(d, ent, node, &ent_lba, &ent_off);
	if (ret < 0) {
		if (cluster)
			usb_free_chain(cluster);
		kfree(node);
		return NULL;
	}
	node->sb = d->sb;
	node->is_dir = is_dir;
	node->size = 0;
	node->cluster = cluster;
	node->ent_lba = ent_lba;
	node->ent_off = ent_off;
	{
		char shortbuf[16];

		short_name(ent, shortbuf, sizeof(shortbuf));
		strncpy(node->name, shortbuf, sizeof(node->name) - 1);
	}
	inode = usb_make_inode(node, dir);
	if (!inode) {
		if (cluster)
			usb_free_chain(cluster);
		kfree(node);
	}
	return inode;
}

static struct inode *usb_vfs_create(struct inode *dir, const char *name)
{
	return usb_create_common(dir, name, 0);
}

static struct inode *usb_vfs_mkdir(struct inode *dir, const char *name)
{
	return usb_create_common(dir, name, 1);
}

static int usb_vfs_unlink(struct inode *dir, const char *name)
{
	struct usb_node *d = dir->private;
	u8 ent[32];
	u64 lba = 0;
	u32 off = 0;
	u8 sec[512];
	u32 cluster;

	if (!d || !d->is_dir)
		return -ENOTDIR;
	if (usb_find_entry_ex(d, name, ent, &lba, &off) < 0)
		return -ENOENT;
	if (ent[11] & 0x10)
		return -EISDIR;
	cluster = (u32)rd16(ent + 26) | ((u32)rd16(ent + 20) << 16);
	if (usb_sect(lba, sec) < 0)
		return -EIO;
	sec[off] = 0xe5;
	if (usb_wsect(lba, sec) < 0)
		return -EIO;
	if (cluster >= 2)
		usb_free_chain(cluster);
	return 0;
}

static int usb_vfs_rmdir(struct inode *dir, const char *name)
{
	struct usb_node *d = dir->private;
	u8 ent[32];
	u64 lba = 0;
	u32 off = 0;
	u8 sec[512];
	u32 cluster;

	if (!d || !d->is_dir)
		return -ENOTDIR;
	if (usb_find_entry_ex(d, name, ent, &lba, &off) < 0)
		return -ENOENT;
	if (!(ent[11] & 0x10))
		return -ENOTDIR;
	cluster = (u32)rd16(ent + 26) | ((u32)rd16(ent + 20) << 16);
	if (cluster >= 2) {
		u8 *cb = kzalloc(d->sb->cluster_size);
		u32 i;

		if (!cb)
			return -ENOMEM;
		if (usb_read_cluster(cluster, cb) < 0) {
			kfree(cb);
			return -EIO;
		}
		for (i = 0; i < d->sb->cluster_size; i += 32) {
			u8 *e = cb + i;
			char shortbuf[16];

			if (e[0] == 0 || e[0] == 0xe5 || (e[11] & 0x08) ||
			    (e[11] & 0x0f) == 0x0f)
				continue;
			short_name(e, shortbuf, sizeof(shortbuf));
			if (strcmp(shortbuf, ".") && strcmp(shortbuf, "..")) {
				kfree(cb);
				return -ENOTEMPTY;
			}
		}
		kfree(cb);
	}
	if (usb_sect(lba, sec) < 0)
		return -EIO;
	sec[off] = 0xe5;
	if (usb_wsect(lba, sec) < 0)
		return -EIO;
	if (cluster >= 2)
		usb_free_chain(cluster);
	return 0;
}

static int usb_vfs_rename(struct inode *old_dir, const char *old_name,
			  struct inode *new_dir, const char *new_name)
{
	struct usb_node *d = old_dir->private;
	u8 ent[32];
	u64 lba = 0;
	u32 off = 0;
	u8 sec[512];
	u8 shortn[12];
	int ret;

	if (!d || !d->is_dir || !new_dir || !new_dir->private)
		return -ENOTDIR;
	if (usb_find_entry_ex(d, old_name, ent, &lba, &off) < 0)
		return -ENOENT;
	if (old_dir != new_dir) {
		struct usb_node *nd = new_dir->private;

		if (usb_find_entry(nd, old_name, ent) == 0)
			return -EEXIST;
		return -EXDEV;
	}
	if (usb_find_entry(d, new_name, sec) == 0)
		return -EEXIST;
	ret = make_short_name(new_name, shortn);
	if (ret < 0)
		return ret;
	if (usb_sect(lba, sec) < 0)
		return -EIO;
	memcpy(sec + off, shortn, 11);
	return usb_wsect(lba, sec) < 0 ? -EIO : 0;
}

static int usb_vfs_setattr(struct inode *inode, u16 mode, u32 uid, u32 gid)
{
	(void)inode;
	(void)mode;
	(void)uid;
	(void)gid;
	return 0;
}

static const struct inode_ops usb_fat_ops = {
	.lookup = usb_vfs_lookup,
	.readdir = usb_vfs_readdir,
	.read = usb_vfs_read,
	.write = usb_vfs_write,
	.truncate = usb_vfs_truncate,
	.create = usb_vfs_create,
	.mkdir = usb_vfs_mkdir,
	.unlink = usb_vfs_unlink,
	.rename = usb_vfs_rename,
	.setattr = usb_vfs_setattr,
};

struct inode *usb_make_inode(struct usb_node *node,
				    struct inode *parent)
{
	struct inode *inode = kzalloc(sizeof(*inode));

	if (!inode)
		return NULL;
	inode->ino = 0x30000 + node->cluster;
	inode->mode = node->is_dir ? (S_IFDIR | 0755) : (S_IFREG | 0644);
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
	usbfs.fatsz = fatsz;
	usbfs.nfats = nfats;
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
	printk("usb-fat32: mounted at /usb rw (%u clusters)\n",
	       (unsigned int)usbfs.clusters);
	return 0;
}
