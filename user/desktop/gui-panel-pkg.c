/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Graphical package manager: shows the installed package database and
 * offers one-click installation of .mexi archives found under /disk.
 */

#include <ironos/io/errno.h>
#include <ironos/io/fs.h>
#include <ironos/io/gfx.h>
#include <ironos/io/print.h>
#include <ironos/io/gui.h>
#include <ironos/io/mexi.h>
#include <ironos/io/pkgdb.h>
#include <ironos/io/string.h>
#include <ironos/io/types.h>

#include "gui.h"

#define PKG_MAX_FILES 16

static struct pkgdb pkg_db;
static int pkg_loaded;
static char pkg_files[PKG_MAX_FILES][64];
static int pkg_file_count;
static int pkg_sel = -1;
static char pkg_msg[96] = "ready";

static int ends_mexi(const char *name)
{
	size_t n = strlen(name);

	return n > 5 && !strcmp(name + n - 5, ".mexi");
}

struct pkg_scan_ctx {
	char (*files)[64];
	int count;
};

static int pkg_scan_cb(const char *name, void *arg)
{
	struct pkg_scan_ctx *ctx = arg;

	if (!name || !ends_mexi(name))
		return 0;
	if (ctx->count >= PKG_MAX_FILES)
		return 0;
	strncpy(ctx->files[ctx->count], name, 63);
	ctx->files[ctx->count][63] = 0;
	ctx->count++;
	return 0;
}

static void pkg_reload(void)
{
	struct pkg_scan_ctx ctx;
	struct io_node *disk = io_fs_lookup("/disk", io_fs_root());

	if (pkg_loaded)
		pkgdb_free(&pkg_db);
	memset(&pkg_db, 0, sizeof(pkg_db));
	if (pkgdb_load(&pkg_db) < 0)
		memset(&pkg_db, 0, sizeof(pkg_db));
	pkg_loaded = 1;
	memset(pkg_files, 0, sizeof(pkg_files));
	pkg_file_count = 0;
	if (disk && IO_IS_DIR(disk->mode)) {
		ctx.files = pkg_files;
		ctx.count = 0;
		io_fs_readdir(disk, pkg_scan_cb, &ctx);
		pkg_file_count = ctx.count;
	}
	if (pkg_sel >= pkg_file_count)
		pkg_sel = pkg_file_count - 1;
}

void gui_pkg_init(void)
{
	pkg_reload();
}

static void pkg_button_rect(const struct window *w, int idx, int *bx, int *by,
			    int *bw, int *bh)
{
	*bx = w->x + gui_scale_px(12) + idx * gui_scale_px(96);
	*by = w->y + TITLE_H + gui_scale_px(8);
	*bw = gui_scale_px(88);
	*bh = gui_scale_px(26);
}

static void pkg_do_install(void)
{
	char path[128];
	int rc;

	if (pkg_sel < 0 || pkg_sel >= pkg_file_count) {
		strcpy(pkg_msg, "select a .mexi package first");
		return;
	}
	snprintf(path, sizeof(path), "/disk/%s", pkg_files[pkg_sel]);
	rc = mexi_install_file(path);
	if (rc < 0)
		snprintf(pkg_msg, sizeof(pkg_msg), "install failed (%d)", rc);
	else
		snprintf(pkg_msg, sizeof(pkg_msg), "installed %s",
			 pkg_files[pkg_sel]);
	gui_notify("Packages", pkg_msg);
	pkg_reload();
}

void gui_pkg_scroll(int delta)
{
	if (pkg_file_count <= 0)
		return;
	if (pkg_sel < 0)
		pkg_sel = 0;
	else
		pkg_sel -= delta;
	if (pkg_sel < 0)
		pkg_sel = 0;
	if (pkg_sel >= pkg_file_count)
		pkg_sel = pkg_file_count - 1;
	gui_mark_dirty();
}

int gui_pkg_click(int x, int y)
{
	struct window *w = (top_win && top_win->app == APP_PACKAGES) ?
		top_win : &pkg_win;
	int bx, by, bw, bh;

	pkg_button_rect(w, 0, &bx, &by, &bw, &bh);
	if (x >= bx && x < bx + bw && y >= by && y < by + bh) {
		pkg_reload();
		strcpy(pkg_msg, "refreshed");
		return 1;
	}
	pkg_button_rect(w, 1, &bx, &by, &bw, &bh);
	if (x >= bx && x < bx + bw && y >= by && y < by + bh) {
		pkg_do_install();
		return 1;
	}
	{
		int list_y = w->y + TITLE_H + gui_scale_px(104);
		int row = (y - list_y) / gui_scale_px(22);

		if (y >= list_y && row >= 0 && row < pkg_file_count) {
			pkg_sel = row;
			return 1;
		}
	}
	return 0;
}

void paint_packages(const struct window *w)
{
	int x = w->x + gui_scale_px(14);
	int y;
	const char *labels[2] = { "Refresh", "Install" };

	if (!pkg_loaded)
		gui_pkg_init();
	gfx_fill(w->x + 1, w->y + TITLE_H, w->w - 2,
		 w->h - TITLE_H - 1, COL_BODY);
	for (int i = 0; i < 2; i++) {
		int bx, by, bw, bh;

		pkg_button_rect(w, i, &bx, &by, &bw, &bh);
		gui_fill_round_rect(bx, by, bw, bh, RADIUS_SM,
				    gui_theme_control_fill());
		gfx_text_size_transparent(bx + (bw - gfx_text_width_size(labels[i], FONT_PX_CAPTION)) / 2,
			      by + gui_scale_px(5), labels[i], COL_TEXT,
			      FONT_PX_CAPTION);
	}
	y = w->y + TITLE_H + gui_scale_px(44);
	{
		char hdr[64];

		snprintf(hdr, sizeof(hdr), "Installed packages (%llu)",
			 (unsigned long long)pkg_db.count);
		gfx_text_size_transparent(x, y, hdr, COL_PROMPT, FONT_PX_BODY);
	}
	y += gui_scale_px(22);
	if (!pkg_db.count)
		gfx_text_size_transparent(x, y, gui_l("none", "无"), COL_MUTED, FONT_PX_BODY);
	for (u64 i = 0; i < pkg_db.count && i < 5; i++) {
		char row[128];

		snprintf(row, sizeof(row), "%s  %s", pkg_db.packages[i].name,
			 pkg_db.packages[i].version);
		gfx_text_size_transparent(x + gui_scale_px(8), y, row, COL_TEXT, FONT_PX_BODY);
		y += gui_scale_px(20);
	}
	y += gui_scale_px(8);
	gfx_hline(x, y, w->w - gui_scale_px(28), COL_PANEL_LINE);
	y += gui_scale_px(10);
	gfx_text_size_transparent(x, y, gui_l("Packages in /disk (.mexi)",
				   "/disk 中的安装包 (.mexi)"),
		      COL_PROMPT, FONT_PX_BODY);
	y += gui_scale_px(22);
	if (!pkg_file_count)
		gfx_text_size_transparent(x, y, gui_l("none", "无"), COL_MUTED, FONT_PX_BODY);
	for (int i = 0; i < pkg_file_count; i++) {
		if (i == pkg_sel)
			gui_blend_round_rect(x - gui_scale_px(4), y - gui_scale_px(2),
					     w->w - gui_scale_px(22),
					     gui_scale_px(20), 4,
					     gui_theme_control_selected(), 150);
		gfx_text_size_transparent(x + gui_scale_px(8), y, pkg_files[i], COL_TEXT,
			      FONT_PX_BODY);
		y += gui_scale_px(22);
	}
	gfx_hline(x, w->y + w->h - gui_scale_px(28), w->w - gui_scale_px(28),
		  COL_PANEL_LINE);
	gfx_text_size_transparent(x, w->y + w->h - gui_scale_px(22), pkg_msg, COL_MUTED,
		      FONT_PX_CAPTION);
}