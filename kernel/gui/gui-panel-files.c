/* SPDX-License-Identifier: GPL-2.0 */

#include <kernel/fat32.h>
#include <kernel/fs.h>
#include <kernel/gfx.h>
#include <kernel/gui.h>
#include <kernel/ntfs.h>
#include <kernel/partition.h>
#include <kernel/printk.h>
#include <kernel/string.h>
#include <kernel/types.h>

#include "gui.h"

struct files_ctx {
	const struct window *w;
	int y;
	int count;
};

static void draw_entry_icon(int x, int y, int dir)
{
	int u = gui_scale_px(1);

	if (dir) {
		gfx_fill(x, y + 2 * u, 5 * u, 3 * u, 0xcf9c3e);
		gfx_fill(x, y + 5 * u, 12 * u, 8 * u, 0xd9a441);
		gfx_rect(x, y + 5 * u, 12 * u, 8 * u, 0x8d6520);
	} else {
		gfx_fill(x + u, y + u, 10 * u, 13 * u, 0xb8c4d4);
		gfx_fill(x + 3 * u, y + 4 * u, 6 * u, u, 0x4a5f78);
		gfx_fill(x + 3 * u, y + 7 * u, 6 * u, u, 0x4a5f78);
		gfx_fill(x + 3 * u, y + 10 * u, 4 * u, u, 0x4a5f78);
	}
}

static void file_row(struct files_ctx *c, const char *name, u64 size, int dir)
{
	const struct window *w = c->w;
	char label[NAME_MAX + 8];
	char meta[40];
	int x = w->x + gui_scale_px(30);
	int right = w->x + w->w - gui_scale_px(16);
	int maxw = right - x - gui_scale_px(90);
	int len;

	draw_entry_icon(w->x + gui_scale_px(14), c->y + 1, dir);

	if (dir)
		snprintf(label, sizeof(label), "%s/", name);
	else
		snprintf(label, sizeof(label), "%s", name);

	if (dir)
		snprintf(meta, sizeof(meta), "%s", gui_l("folder", "文件夹"));
	else if (size >= 1024)
		snprintf(meta, sizeof(meta), "%llu KiB",
			 (unsigned long long)((size + 1023) >> 10));
	else
		snprintf(meta, sizeof(meta), "%llu B",
			 (unsigned long long)size);

	len = (int)strlen(label);
	while (len > 0 && gfx_text_width(label) > maxw) {
		/* Trim a whole UTF-8 sequence, never half a CJK character. */
		len--;
		while (len > 0 && (label[len] & 0xc0) == 0x80)
			len--;
		label[len] = 0;
	}

	gfx_text(x, c->y, label, COL_TEXT, COL_BODY);
	gfx_text(right - gfx_text_width(meta), c->y, meta, COL_MUTED, COL_BODY);

	c->y += gui_scale_px(20);
	c->count++;
}

static int files_cb(const char *name, u64 size, u8 attr, void *arg)
{
	file_row((struct files_ctx *)arg, name, size, (attr & 0x10) != 0);
	return 0;
}

static const char *ntfs_mount_name(u32 start_lba)
{
	int i;

	for (i = 0; i < ntfs_mount_count(); i++) {
		const struct ntfs_mount_info *m = ntfs_mount_get(i);

		if (m && m->start_lba == start_lba)
			return m->name;
	}

	return NULL;
}

void paint_files(const struct window *w)
{
	struct files_ctx c;
	struct dentry *de;
	int x = w->x + gui_scale_px(16);
	int inset = gui_scale_px(32);

	gfx_fill(w->x + 1, w->y + TITLE_H, w->w - 2,
		 w->h - TITLE_H - 1, COL_BODY);

	gfx_text(x, w->y + TITLE_H + gui_scale_px(12),
		 gui_l("This PC", "此电脑"), COL_TEXT, COL_BODY);
	gfx_text(x + gui_scale_px(80), w->y + TITLE_H + gui_scale_px(12),
		 gui_l("local disks and memory files",
		       "本机磁盘与内存文件"), COL_MUTED, COL_BODY);
	gfx_hline(x, w->y + TITLE_H + gui_scale_px(34), w->w - inset,
		  COL_PANEL_LINE);

	c.w = w;
	c.y = w->y + TITLE_H + gui_scale_px(48);
	c.count = 0;

	gfx_text(x, c.y, "/   ramfs", COL_PROMPT, COL_BODY);
	c.y += gui_scale_px(22);

	for (de = ramfs_root()->children; de; de = de->next)
		file_row(&c, de->name, de->inode ? de->inode->size : 0,
			 de->inode && S_ISDIR(de->inode->mode));

	c.y += gui_scale_px(10);
	gfx_hline(x, c.y - gui_scale_px(4), w->w - inset, COL_PANEL_LINE);

	if (fat32_ready()) {
		const struct fat32_info *fi = fat32_get_info();
		char hdr[64];

		snprintf(hdr, sizeof(hdr), "/disk   FAT32  %u MiB",
			 (unsigned int)(fi->total_sectors >> 11));
		gfx_text(x, c.y, hdr, COL_PROMPT, COL_BODY);
		c.y += gui_scale_px(22);
		fat32_list("/", files_cb, &c);
	} else {
		gfx_text(x, c.y, gui_l("/disk   not mounted",
				      "/disk   未挂载"), COL_MUTED, COL_BODY);
		c.y += gui_scale_px(22);
	}

	c.y += gui_scale_px(10);
	gfx_hline(x, c.y - gui_scale_px(4), w->w - inset, COL_PANEL_LINE);

	gfx_text(x, c.y, gui_l("Disk partitions", "磁盘分区"), COL_PROMPT,
		 COL_BODY);
	c.y += gui_scale_px(22);

	if (part_count() == 0) {
		gfx_text(x, c.y, gui_l("no partition table found",
				      "未找到分区表"), COL_MUTED,
			 COL_BODY);
		c.y += gui_scale_px(20);
	}

	for (int i = 0; i < part_count(); i++) {
		const struct partition_info *p = part_get(i);
		const char *mount;
		char label[80];

		if (!p)
			continue;

		mount = p->fs == PART_FS_NTFS ?
			ntfs_mount_name(p->start_lba) : NULL;
		if (mount)
			snprintf(label, sizeof(label),
				 "p%d  %s  %llu MiB  %s  -> /%s",
				 p->index, part_fs_name(p->fs),
				 (unsigned long long)(p->sectors >> 11),
				 p->bootable ? gui_l("active", "活动") :
					       gui_l("data", "数据"), mount);
		else
			snprintf(label, sizeof(label),
				 "p%d  %s  %llu MiB  %s",
				 p->index, part_fs_name(p->fs),
				 (unsigned long long)(p->sectors >> 11),
				 p->bootable ? gui_l("active", "活动") :
					       gui_l("data", "数据"));

		gfx_text(x, c.y, label, COL_TEXT, COL_BODY);
		c.y += gui_scale_px(20);
	}

	{
		char status[64];
		const char *note = gui_l("read-only snapshot", "只读快照");

		snprintf(status, sizeof(status), "%d %s", c.count,
			 gui_l("items", "项"));
		gfx_text_size(x, w->y + w->h - gui_scale_px(26), status,
			      COL_MUTED, COL_BODY, FONT_PX_CAPTION);
		gfx_text_size(w->x + w->w - gui_scale_px(16) -
			      gfx_text_width_size(note, FONT_PX_CAPTION),
			      w->y + w->h - gui_scale_px(26), note,
			      COL_MUTED, COL_BODY, FONT_PX_CAPTION);
	}
}
