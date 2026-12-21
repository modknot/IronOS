/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Graphical file manager: browse /disk (or ramfs), enter directories,
 * create files/folders, rename and delete through the VFS.  Opening a
 * regular file routes to the text editor or the image viewer.
 */

#include <ironos/io/errno.h>
#include <ironos/io/storage.h>
#include <ironos/io/fs.h>
#include <ironos/io/gfx.h>
#include <ironos/io/print.h>
#include <ironos/io/gui.h>
#include <ironos/io/memory.h>
#include <ironos/io/string.h>
#include <ironos/io/types.h>

#include "gui.h"

#define FILES_MAX_ENTRIES 32
#define FILES_BTN_COUNT 6

struct files_entry {
	char name[IO_NAME_MAX + 1];
	u64 size;
	int is_dir;
};

static struct io_node *files_cwd;
static char files_path[IO_PATH_MAX] = "/disk";
static struct files_entry files_entries[FILES_MAX_ENTRIES];
static int files_count;
static int files_sel = -1;
static int files_top;
static char files_msg[96];

static const char *btn_labels[FILES_BTN_COUNT] = {
	"Open", "Up", "New File", "New Dir", "Rename", "Delete"
};

void gui_files_init(void)
{
	struct io_node *disk = io_fs_lookup("/disk", io_fs_root());

	if (disk && IO_IS_DIR(disk->mode)) {
		files_cwd = disk;
		strcpy(files_path, "/disk");
	} else {
		files_cwd = io_fs_root();
		strcpy(files_path, "/");
	}
	files_sel = -1;
	strcpy(files_msg, "ready");
}

struct files_scan_ctx {
	struct files_entry *entries;
	int *count;
};

static int files_scan_cb(const char *name, void *arg)
{
	struct files_scan_ctx *ctx = arg;
	struct io_node *child;

	if (!name || !strcmp(name, ".") || !strcmp(name, ".."))
		return 0;
	if (*ctx->count >= FILES_MAX_ENTRIES)
		return 0;
	child = io_fs_child(files_cwd, name);
	strncpy(ctx->entries[*ctx->count].name, name, IO_NAME_MAX);
	ctx->entries[*ctx->count].size = child ? child->size : 0;
	ctx->entries[*ctx->count].is_dir = child && IO_IS_DIR(child->mode);
	(*ctx->count)++;
	return 0;
}

static int suffix_eq(const char *s, const char *suffix)
{
	size_t a = strlen(s);
	size_t b = strlen(suffix);

	if (a < b)
		return 0;
	s += a - b;
	while (*s && *suffix) {
		unsigned char ca = (unsigned char)*s++;
		unsigned char cb = (unsigned char)*suffix++;

		if (ca >= 'A' && ca <= 'Z')
			ca = (unsigned char)(ca + 32);
		if (cb >= 'A' && cb <= 'Z')
			cb = (unsigned char)(cb + 32);
		if (ca != cb)
			return 0;
	}
	return *s == *suffix;
}

static struct files_entry files_tmp[FILES_MAX_ENTRIES];

static void files_rescan(void)
{
	struct files_scan_ctx ctx;
	int n = 0;

	if (!files_cwd)
		gui_files_init();
	memset(files_tmp, 0, sizeof(files_tmp));
	ctx.entries = files_tmp;
	ctx.count = &n;
	if (files_cwd)
		io_fs_readdir(files_cwd, files_scan_cb, &ctx);
	memcpy(files_entries, files_tmp, sizeof(files_tmp));
	files_count = n;
	for (int i = 1; i < files_count; i++) {
		int j = i;

		while (j > 0 &&
		       (files_entries[j].is_dir > files_entries[j - 1].is_dir ||
			(files_entries[j].is_dir == files_entries[j - 1].is_dir &&
			 strcmp(files_entries[j].name, files_entries[j - 1].name) < 0))) {
			struct files_entry tmp = files_entries[j];

			files_entries[j] = files_entries[j - 1];
			files_entries[j - 1] = tmp;
			j--;
		}
	}
	if (files_sel >= files_count)
		files_sel = files_count - 1;
	if (files_top > 0 && files_top >= files_count)
		files_top = files_count > 0 ? files_count - 1 : 0;
}

static int btn_rect(const struct window *w, int index, int *bx, int *by,
		    int *bw, int *bh)
{
	*bx = w->x + gui_scale_px(12) + index * gui_scale_px(96);
	*by = w->y + TITLE_H + gui_scale_px(8);
	*bw = gui_scale_px(88);
	*bh = gui_scale_px(26);
	return 1;
}

static void set_msg(const char *a, const char *b, int ret)
{
	if (ret < 0)
		snprintf(files_msg, sizeof(files_msg), "%s %s: err %d",
			 a, b ? b : "", ret);
	else
		snprintf(files_msg, sizeof(files_msg), "%s ok", a);
}

static int unique_name(const char *base, const char *ext, char *out, size_t max)
{
	int i = 0;

	while (i < 99) {
		if (i == 0)
			snprintf(out, max, "%s%s", base, ext);
		else
			snprintf(out, max, "%s%d%s", base, i, ext);
		if (!io_fs_child(files_cwd, out))
			return 0;
		i++;
	}
	return -1;
}

static void files_open_selected(void)
{
	struct files_entry *e;
	struct io_node *child;
	const char *dot;
	int rc;

	if (files_sel < 0 || files_sel >= files_count) {
		strcpy(files_msg, "no selection");
		return;
	}
	e = &files_entries[files_sel];
	child = io_fs_child(files_cwd, e->name);
	if (!child) {
		strcpy(files_msg, "lookup failed");
		return;
	}
	if (e->is_dir) {
		size_t len = strlen(files_path);

		if (strcmp(files_path, "/") && len + strlen(e->name) + 2 < IO_PATH_MAX) {
			files_path[len] = '/';
			strcpy(files_path + len + 1, e->name);
		}
		files_cwd = child;
		files_sel = -1;
		strcpy(files_msg, "entered folder");
		files_rescan();
		return;
	}
	dot = strrchr(e->name, '.');
	if (suffix_eq(e->name, ".bmp") || suffix_eq(e->name, ".ppm") ||
	    suffix_eq(e->name, ".pnm")) {
		rc = gui_viewer_open(child);
		if (rc == 0)
			gui_launch_app(APP_VIEWER);
		else
			set_msg("viewer", e->name, rc);
	} else {
		rc = gui_editor_open(child);
		if (rc == 0)
			gui_launch_app(APP_EDITOR);
		else
			set_msg("editor", e->name, rc);
	}
}

static void files_open_parent(void)
{
	size_t len;

	if (!files_cwd || files_cwd == io_fs_root()) {
		strcpy(files_msg, "at root");
		return;
	}
	if (files_cwd->parent) {
		files_cwd = files_cwd->parent;
	} else {
		files_cwd = io_fs_root();
		files_path[0] = '/';
		files_path[1] = 0;
		files_sel = -1;
		files_rescan();
		return;
	}
	len = strlen(files_path);
	while (len > 1 && files_path[len - 1] != '/')
		len--;
	if (len > 1)
		len--;
	files_path[len] = 0;
	if (!files_path[0])
		strcpy(files_path, "/");
	files_sel = -1;
	files_rescan();
	strcpy(files_msg, "parent folder");
}

static void files_do_new(int is_dir)
{
	char name[IO_NAME_MAX + 1];
	int rc;

	if (unique_name(is_dir ? "NEWDIR" : "NEW.TXT", "", name, sizeof(name)) < 0) {
		strcpy(files_msg, "no free name");
		return;
	}
	if (is_dir)
		rc = io_fs_mkdir(files_cwd, name);
	else
		rc = io_fs_create_file(files_cwd, name) ? 0 : -EIO;
	set_msg(is_dir ? "mkdir" : "create", name, rc);
	files_rescan();
	gui_notify("Files", files_msg);
}

static void files_do_rename(void)
{
	char name[IO_NAME_MAX + 1];
	const char *dot;
	int rc;

	if (files_sel < 0 || files_sel >= files_count) {
		strcpy(files_msg, "no selection");
		return;
	}
	dot = strrchr(files_entries[files_sel].name, '.');
	if (dot && dot != files_entries[files_sel].name)
		unique_name("RENAMED", dot, name, sizeof(name));
	else
		unique_name("RENAMED", "", name, sizeof(name));
	rc = io_fs_rename(files_cwd, files_entries[files_sel].name, name);
	set_msg("rename", name, rc);
	files_sel = -1;
	files_rescan();
	gui_notify("Files", files_msg);
}

static void files_do_delete(void)
{
	int rc;

	if (files_sel < 0 || files_sel >= files_count) {
		strcpy(files_msg, "no selection");
		return;
	}
	if (files_entries[files_sel].is_dir)
		rc = io_fs_rmdir(files_cwd, files_entries[files_sel].name);
	else
		rc = io_fs_unlink(files_cwd, files_entries[files_sel].name);
	set_msg("delete", files_entries[files_sel].name, rc);
	files_sel = -1;
	files_rescan();
	gui_notify("Files", files_msg);
}

void gui_files_scroll(int delta)
{
	int max_rows = (files_win.h - TITLE_H - gui_scale_px(104)) /
		       gui_scale_px(22);

	if (max_rows < 1)
		max_rows = 1;
	if (files_count <= 0)
		return;
	if (files_sel < 0)
		files_sel = 0;
	else
		files_sel -= delta;
	if (files_sel < 0)
		files_sel = 0;
	if (files_sel >= files_count)
		files_sel = files_count - 1;
	if (files_sel < files_top)
		files_top = files_sel;
	if (files_sel >= files_top + max_rows)
		files_top = files_sel - max_rows + 1;
	if (files_top < 0)
		files_top = 0;
	gui_mark_dirty();
}

int gui_files_click(int x, int y)
{
	struct window *w = (top_win && top_win->app == APP_FILES) ?
		top_win : &files_win;
	int list_y;

	for (int i = 0; i < FILES_BTN_COUNT; i++) {
		int bx, by, bw, bh;

		btn_rect(w, i, &bx, &by, &bw, &bh);
		if (x >= bx && x < bx + bw && y >= by && y < by + bh) {
			if (i == 0)
				files_open_selected();
			else if (i == 1)
				files_open_parent();
			else if (i == 2)
				files_do_new(0);
			else if (i == 3)
				files_do_new(1);
			else if (i == 4)
				files_do_rename();
			else
				files_do_delete();
			files_rescan();
			return 1;
		}
	}
	list_y = w->y + TITLE_H + gui_scale_px(46);
	if (y >= list_y) {
		int row = files_top + (y - list_y) / gui_scale_px(22);

		if (row >= 0 && row < files_count) {
			files_sel = row;
			return 1;
		}
	}
	return 0;
}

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

void paint_files(const struct window *w)
{
	int x = w->x + gui_scale_px(14);
	int y;
	int max_rows;

	if (!files_cwd)
		gui_files_init();
	files_rescan();
	gfx_fill(w->x + 1, w->y + TITLE_H, w->w - 2,
		 w->h - TITLE_H - 1, COL_BODY);
	gfx_text_size_transparent(x, w->y + TITLE_H + gui_scale_px(44), files_path,
		      COL_TEXT, FONT_PX_BODY);

	for (int i = 0; i < FILES_BTN_COUNT; i++) {
		int bx, by, bw, bh;
		const char *label = btn_labels[i];

		btn_rect(w, i, &bx, &by, &bw, &bh);
		gui_fill_round_rect(bx, by, bw, bh, RADIUS_SM,
				    gui_theme_control_fill());
		gfx_text_size_transparent(bx + (bw - gfx_text_width_size(label, FONT_PX_CAPTION)) / 2,
			      by + gui_scale_px(5), label, COL_TEXT,
			      FONT_PX_CAPTION);
	}

	y = w->y + TITLE_H + gui_scale_px(68);
	max_rows = (w->y + w->h - gui_scale_px(36) - y) / gui_scale_px(22);
	if (max_rows < 1)
		max_rows = 1;
	if (files_count == 0)
		gfx_text_size_transparent(x, y, gui_l("(empty folder)", "（空文件夹）"),
			      COL_MUTED, FONT_PX_BODY);
	for (int i = files_top; i < files_count && i < files_top + max_rows; i++) {
		char meta[32];
		int rx = w->x + w->w - gui_scale_px(16);

		if (i == files_sel)
			gui_blend_round_rect(x - gui_scale_px(4), y - gui_scale_px(2),
					     w->w - gui_scale_px(20),
					     gui_scale_px(20), 4,
					     gui_theme_control_selected(), 150);
		draw_entry_icon(x, y + 1, files_entries[i].is_dir);
		if (files_entries[i].is_dir)
			snprintf(meta, sizeof(meta), "%s",
				 gui_l("folder", "文件夹"));
		else if (files_entries[i].size >= 1024)
			snprintf(meta, sizeof(meta), "%llu KiB",
				 (unsigned long long)((files_entries[i].size + 1023) >> 10));
		else
			snprintf(meta, sizeof(meta), "%llu B",
				 (unsigned long long)files_entries[i].size);
		gfx_text_size_transparent(x + gui_scale_px(22), y, files_entries[i].name,
			      COL_TEXT, FONT_PX_BODY);
		gfx_text_size_transparent(rx - gfx_text_width_size(meta, FONT_PX_CAPTION), y + 2,
			      meta, COL_MUTED, FONT_PX_CAPTION);
		y += gui_scale_px(22);
	}
	gfx_hline(x, w->y + w->h - gui_scale_px(28), w->w - gui_scale_px(28),
		  COL_PANEL_LINE);
	gfx_text_size_transparent(x, w->y + w->h - gui_scale_px(22), files_msg, COL_MUTED,
		      FONT_PX_CAPTION);
	{
		char status[32];

		snprintf(status, sizeof(status), "%d %s", files_count,
			 gui_l("items", "项"));
		gfx_text_size_transparent(w->x + w->w - gui_scale_px(16) -
			      gfx_text_width_size(status, FONT_PX_CAPTION),
			      w->y + w->h - gui_scale_px(22), status, COL_MUTED,
			      FONT_PX_CAPTION);
	}
}