/* SPDX-License-Identifier: GPL-2.0 */
#include "ironos_rt.h"
#include <ironos/io/io.h>

#define EDIT_MAX_LINES 128
#define EDIT_LINE_MAX 96
#define EDIT_PROMPT "edit> "

static char edit_lines[EDIT_MAX_LINES][EDIT_LINE_MAX];
static int edit_count;
static int edit_dirty;
static char edit_path[160];

static void edit_clear(void)
{
	int i;

	for (i = 0; i < EDIT_MAX_LINES; i++)
		edit_lines[i][0] = '\0';
	edit_count = 0;
	edit_dirty = 0;
}

static void edit_load(void)
{
	char chunk[512];
	long handle;
	long n;
	int line = 0;
	size_t used = 0;

	handle = io_file_open(edit_path, IO_OPEN_READ);
	if (handle < 0) {
		rt_printf("edit: new file %s\n", edit_path);
		return;
	}
	while ((n = io_file_read(handle, chunk, sizeof(chunk))) > 0) {
		long i;

		for (i = 0; i < n; i++) {
			char c = chunk[i];

			if (c == '\r')
				continue;
			if (c == '\n') {
				edit_lines[line][used] = '\0';
				if (line + 1 < EDIT_MAX_LINES) {
					line++;
					used = 0;
				}
			} else if (line < EDIT_MAX_LINES &&
				   used + 1 < EDIT_LINE_MAX) {
				edit_lines[line][used++] = c;
			}
		}
	}
	edit_count = line;
	if (used && edit_count < EDIT_MAX_LINES)
		edit_count++;
	(void)io_file_close(handle);
	rt_printf("edit: loaded %d lines from %s\n", edit_count, edit_path);
}

static void edit_print(void)
{
	int i;

	for (i = 0; i < edit_count; i++)
		rt_printf("%3d: %s\n", i + 1, edit_lines[i]);
	rt_printf("edit: %d lines%s\n", edit_count,
		  edit_dirty ? " (modified)" : "");
}

static int edit_save(void)
{
	long handle;
	int i;
	size_t total = 0;

	handle = io_file_open(edit_path, IO_OPEN_WRITE |
				  IO_OPEN_CREATE | IO_OPEN_TRUNC);
	if (handle < 0) {
		rt_printf("edit: cannot write %s\n", edit_path);
		return -1;
	}
	for (i = 0; i < edit_count; i++) {
		size_t length = rt_strlen(edit_lines[i]);

		if (length) {
			long written = io_file_write(handle, edit_lines[i],
							 length);

			if (written != (long)length) {
				rt_printf("edit: write failed\n");
				(void)io_file_close(handle);
				return -1;
			}
			total += (size_t)written;
		}
		if (io_file_write(handle, "\n", 1) != 1) {
			rt_printf("edit: write failed\n");
			(void)io_file_close(handle);
			return -1;
		}
		total++;
	}
	(void)io_file_close(handle);
	edit_dirty = 0;
	rt_printf("edit: wrote %lu bytes to %s\n",
		  (unsigned long)total, edit_path);
	return 0;
}

static int edit_insert(int index, const char *text)
{
	int i;

	if (index < 0 || index > edit_count || edit_count >= EDIT_MAX_LINES)
		return -1;
	for (i = edit_count; i > index; i--)
		rt_strcpy(edit_lines[i], edit_lines[i - 1]);
	rt_strncpy(edit_lines[index], text, EDIT_LINE_MAX - 1);
	edit_lines[index][EDIT_LINE_MAX - 1] = '\0';
	edit_count++;
	edit_dirty = 1;
	return 0;
}

static int edit_delete(int index)
{
	int i;

	if (index < 0 || index >= edit_count)
		return -1;
	for (i = index; i + 1 < edit_count; i++)
		rt_strcpy(edit_lines[i], edit_lines[i + 1]);
	edit_count--;
	edit_lines[edit_count][0] = '\0';
	edit_dirty = 1;
	return 0;
}

static void edit_help(void)
{
	rt_puts("commands:\n");
	rt_puts("  p            print lines\n");
	rt_puts("  a <text>     append a line\n");
	rt_puts("  i <n> <text> insert before line n\n");
	rt_puts("  r <n> <text> replace line n\n");
	rt_puts("  d <n>        delete line n\n");
	rt_puts("  w            save\n");
	rt_puts("  q / q!       quit / discard changes\n");
}

int ironos_main(int argc, char **argv)
{
	char line[220];

	if (argc < 2) {
		rt_puts("usage: edit <file>\n");
		return 2;
	}
	rt_strncpy(edit_path, argv[1], sizeof(edit_path) - 1);
	edit_path[sizeof(edit_path) - 1] = '\0';
	edit_clear();
	edit_load();
	edit_print();
	for (;;) {
		long length;
		char *arg;

		rt_puts(EDIT_PROMPT);
		length = rt_getline(line, sizeof(line));
		if (length < 0)
			return 1;
		if (length == 0)
			continue;
		if (!rt_strcmp(line, "q")) {
			if (edit_dirty) {
				rt_puts("edit: unsaved changes (w to save, q! to discard)\n");
				continue;
			}
			break;
		}
		if (!rt_strcmp(line, "q!"))
			break;
		if (!rt_strcmp(line, "w")) {
			edit_save();
			continue;
		}
		if (!rt_strncmp(line, "y ", 2)) {
			int index = rt_atoi(line + 2) - 1;

			if (index < 0 || index >= edit_count)
				rt_puts("edit: invalid line\n");
			else
				rt_printf("edit: copied %ld bytes\n",
					  io_clipboard_set(edit_lines[index]));
			continue;
		}
		if (!rt_strcmp(line, "v") || !rt_strncmp(line, "v ", 2)) {
			char clip[2048];
			long n = io_clipboard_get(clip, sizeof(clip) - 1);
			int index = line[1] ? rt_atoi(line + 2) - 1 : edit_count;

			if (n < 0) {
				rt_puts("edit: clipboard empty\n");
				continue;
			}
			clip[n] = '\0';
			if (edit_insert(index, clip) < 0)
				rt_puts("edit: cannot insert here\n");
			continue;
		}
		if (!rt_strcmp(line, "p")) {
			edit_print();
			continue;
		}
		if (!rt_strcmp(line, "h") || !rt_strcmp(line, "?")) {
			edit_help();
			continue;
		}
		if (!rt_strncmp(line, "a ", 2) || !rt_strcmp(line, "a")) {
			arg = line[1] ? line + 2 : line + 1;
			if (edit_insert(edit_count, arg) < 0)
				rt_puts("edit: too many lines\n");
			continue;
		}
		if (!rt_strncmp(line, "i ", 2) || !rt_strncmp(line, "r ", 2) ||
		    !rt_strncmp(line, "d ", 2)) {
			char command = line[0];
			char *p = line + 2;
			int number;
			char *text;
			int index;

			while (*p == ' ')
				p++;
			number = rt_atoi(p);
			while (*p && *p != ' ')
				p++;
			while (*p == ' ')
				p++;
			text = p;
			if (command == 'd') {
				if (edit_delete(number - 1) < 0)
					rt_puts("edit: no such line\n");
			} else if (command == 'i') {
				index = number - 1;
				if (index < 0)
					index = 0;
				if (edit_insert(index, text) < 0)
					rt_puts("edit: cannot insert\n");
			} else {
				index = number - 1;
				if (index < 0 || index >= edit_count) {
					rt_puts("edit: no such line\n");
				} else {
					rt_strncpy(edit_lines[index], text,
						   EDIT_LINE_MAX - 1);
					edit_lines[index][EDIT_LINE_MAX - 1] = '\0';
					edit_dirty = 1;
				}
			}
			continue;
		}
		rt_puts("edit: unknown command (h for help)\n");
	}
	rt_puts("edit: bye\n");
	return 0;
}