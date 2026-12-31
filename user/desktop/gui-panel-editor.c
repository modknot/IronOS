/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Graphical text editor.  Files opened from the file manager share this
 * 2 KiB buffer; printable keys edit, Enter inserts a newline, Backspace
 * deletes, Ctrl+S or the Save button writes back through the VFS.
 */

#include <ironos/io/errno.h>
#include <ironos/io/fs.h>
#include <ironos/io/gfx.h>
#include <ironos/io/print.h>
#include <ironos/io/gui.h>
#include <ironos/io/string.h>
#include <ironos/io/types.h>

#include "gui.h"

#define EDIT_MAX 2048

static char edit_text[EDIT_MAX];
static size_t edit_len;
static struct io_node *edit_file;
static char edit_name[96] = "untitled.txt";
static char edit_status[64] = "ready";
static int edit_dirty;
static int edit_scroll;

void gui_mark_dirty(void);

int gui_editor_open(struct io_node *file)
{
	ssize_t n;

	if (!file || !IO_IS_FILE(file->mode))
		return -EINVAL;
	edit_file = file;
	edit_len = 0;
	edit_dirty = 0;
	edit_scroll = 0;
	memset(edit_text, 0, sizeof(edit_text));
	n = io_fs_read_at(file, edit_text, EDIT_MAX - 1, 0);
	if (n < 0) {
		strcpy(edit_status, "read failed");
		return (int)n;
	}
	edit_len = (size_t)n;
	if (edit_len >= EDIT_MAX)
		edit_len = EDIT_MAX - 1;
	edit_text[edit_len] = 0;
	strcpy(edit_name, "file");
	strcpy(edit_status, "opened");
	gui_mark_dirty();
	return 0;
}

static int editor_save(void)
{
	ssize_t n;
	int rc;

	if (!edit_file) {
		strcpy(edit_status, "no file");
		return -1;
	}
	n = io_fs_write_at(edit_file, edit_text, edit_len, 0);
	if (n < 0 || (size_t)n != edit_len) {
		strcpy(edit_status, "write failed");
		return -1;
	}
	rc = io_fs_truncate(edit_file, edit_len);
	if (rc < 0 && rc != -ENOSYS) {
		strcpy(edit_status, "truncate failed");
		return -1;
	}
	edit_dirty = 0;
	strcpy(edit_status, "saved");
	gui_notify("Editor", "File saved");
	return 0;
}

int gui_editor_key(char c)
{
	if (c == 3) {
		snprintf(edit_status, sizeof(edit_status),
			 io_clipboard_set(edit_text) >= 0 ?
			 "copied" : "clipboard failed");
		gui_mark_dirty();
		return 1;
	}
	if (c == 22) {
		char pasted[256];

		if (io_clipboard_get(pasted, sizeof(pasted) - 1) > 0) {
			size_t n = strlen(pasted);
			size_t room = EDIT_MAX - 1 - edit_len;

			if (n > room)
				n = room;
			memcpy(edit_text + edit_len, pasted, n);
			edit_len += n;
			edit_text[edit_len] = '\0';
			edit_dirty = 1;
			strcpy(edit_status, "pasted");
		} else {
			strcpy(edit_status, "clipboard empty");
		}
		gui_mark_dirty();
		return 1;
	}
	if (edit_len + 2 >= EDIT_MAX && c != 8 && c != 127 && c != 19) {
		strcpy(edit_status, "buffer full");
		return 1;
	}
	if (c == 19) {
		editor_save();
	} else if (c == 8 || c == 127) {
		if (edit_len > 0) {
			edit_len--;
			edit_text[edit_len] = 0;
			edit_dirty = 1;
			strcpy(edit_status, "modified");
		}
	} else if (c == '\r' || c == '\n') {
		edit_text[edit_len++] = '\n';
		edit_text[edit_len] = 0;
		edit_dirty = 1;
		strcpy(edit_status, "modified");
	} else if ((unsigned char)c >= 32 && (unsigned char)c < 127) {
		edit_text[edit_len++] = c;
		edit_text[edit_len] = 0;
		edit_dirty = 1;
		strcpy(edit_status, "modified");
	}
	gui_mark_dirty();
	return 1;
}

int gui_editor_insert(const char *text)
{
	size_t n;

	if (!edit_file || !text)
		return 0;
	if (!top_win || top_win->app != APP_EDITOR)
		return 0;
	n = strlen(text);
	if (edit_len + n + 1 >= EDIT_MAX)
		return 0;
	memcpy(edit_text + edit_len, text, n);
	edit_len += n;
	edit_text[edit_len] = 0;
	edit_dirty = 1;
	strcpy(edit_status, "modified");
	gui_mark_dirty();
	return 1;
}

void gui_editor_scroll(int delta)
{
	int lines = 1;
	int max_scroll;

	for (size_t i = 0; i < edit_len; i++)
		if (edit_text[i] == '\n')
			lines++;
	max_scroll = lines > 12 ? lines - 12 : 0;
	edit_scroll -= delta;
	if (edit_scroll < 0)
		edit_scroll = 0;
	if (edit_scroll > max_scroll)
		edit_scroll = max_scroll;
	gui_mark_dirty();
}

int gui_keyboard_filter(char c)
{
	if (top_win && top_win->visible && !top_win->minimized &&
	    top_win->app == APP_EDITOR)
		return gui_editor_key(c);
	if (top_win && top_win->visible && !top_win->minimized &&
	    top_win->app == APP_CALCULATOR)
		return gui_calc_key(c);
	return 0;
}

int gui_editor_click(int x, int y)
{
	struct window *w = (top_win && top_win->app == APP_EDITOR) ?
		top_win : &edit_win;
	int bx = w->x + gui_scale_px(12);
	int by = w->y + TITLE_H + gui_scale_px(8);
	int bw = gui_scale_px(76);
	int bh = gui_scale_px(26);

	if (x >= bx && x < bx + bw && y >= by && y < by + bh) {
		editor_save();
		return 1;
	}
	return 0;
}

void paint_editor(const struct window *w)
{
	int x = w->x + gui_scale_px(14);
	int y;
	int max_cols;
	size_t pos = 0;
	char line[128];

	gfx_fill(w->x + 1, w->y + TITLE_H, w->w - 2,
		 w->h - TITLE_H - 1, COL_BODY);
	{
		int bx = w->x + gui_scale_px(12);
		int by = w->y + TITLE_H + gui_scale_px(8);
		int bw = gui_scale_px(76);
		int bh = gui_scale_px(26);

		gui_fill_round_rect(bx, by, bw, bh, RADIUS_SM,
				    gui_theme_control_fill());
		gfx_text_size_transparent(bx + gui_scale_px(18), by + gui_scale_px(5),
			      gui_l("Save", "保存"), COL_TEXT, FONT_PX_CAPTION);
	}
	gfx_text_size_transparent(x + gui_scale_px(92), w->y + TITLE_H + gui_scale_px(14),
		      edit_name, COL_MUTED, FONT_PX_CAPTION);
	{
		const char *st = edit_dirty ? "modified" : edit_status;

		gfx_text_size_transparent(w->x + w->w - gui_scale_px(16) -
			      gfx_text_width_size(st, FONT_PX_CAPTION),
			      w->y + TITLE_H + gui_scale_px(14), st,
			      edit_dirty ? COL_PROMPT : COL_MUTED, FONT_PX_CAPTION);
	}
	gfx_hline(x, w->y + TITLE_H + gui_scale_px(38), w->w - gui_scale_px(28),
		  COL_PANEL_LINE);
	y = w->y + TITLE_H + gui_scale_px(48);
	max_cols = (w->w - gui_scale_px(36)) / 8;
	if (max_cols > 110)
		max_cols = 110;
	if (max_cols < 8)
		max_cols = 8;
	{
		int skip = edit_scroll;

		while (pos < edit_len && y < w->y + w->h - gui_scale_px(24)) {
			size_t n = 0;
			size_t p = pos;

			while (p < edit_len && edit_text[p] != '\n' &&
			       n < (size_t)max_cols) {
				char c = edit_text[p++];

				line[n++] = (c == '\t') ? ' ' : c;
			}
			line[n] = 0;
			pos = p;
			if (pos < edit_len && edit_text[pos] == '\n')
				pos++;
			if (skip > 0) {
				skip--;
				continue;
			}
			gfx_text_mono(x, y, line, COL_TEXT, COL_BODY);
			y += gui_scale_px(14);
		}
	}
	{
		int cx = x + (int)((edit_len % 1) ? 0 : 0);
		int cy = y;

		gfx_fill(x, cy, gui_scale_px(7), gui_scale_px(12), COL_ACCENT);
		(void)cx;
	}
	gfx_hline(x, w->y + w->h - gui_scale_px(26), w->w - gui_scale_px(28),
		  COL_PANEL_LINE);
	{
		char status[80];

		snprintf(status, sizeof(status), "%u bytes, Ctrl+S saves",
			 (unsigned int)edit_len);
		gfx_text_size_transparent(x, w->y + w->h - gui_scale_px(21), status,
			      COL_MUTED, FONT_PX_CAPTION);
	}
}