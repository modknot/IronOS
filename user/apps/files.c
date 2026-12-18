/* SPDX-License-Identifier: GPL-2.0 */
#include "ironos_rt.h"

#define FILES_PATH_MAX 200
#define FILES_PROMPT "files> "

static char files_cwd[FILES_PATH_MAX];

static void files_join(char *out, size_t size, const char *path)
{
	size_t used;

	if (size < 2)
		return;
	if (!path || !path[0]) {
		rt_strncpy(out, files_cwd, size - 1);
		out[size - 1] = '\0';
		return;
	}
	if (path[0] == '/') {
		rt_strncpy(out, path, size - 1);
		out[size - 1] = '\0';
		return;
	}
	rt_strncpy(out, files_cwd, size - 1);
	out[size - 1] = '\0';
	used = rt_strlen(out);
	if (!used || out[used - 1] != '/') {
		if (used + 1 >= size) {
			out[size - 1] = '\0';
			return;
		}
		out[used++] = '/';
		out[used] = '\0';
	}
	if (used < size - 1)
		rt_strncpy(out + used, path, size - used - 1);
	out[size - 1] = '\0';
}

static char *files_skip(char *text)
{
	while (*text == ' ' || *text == '\t')
		text++;
	return text;
}

static char *files_next(char *text)
{
	char *p = files_skip(text);

	while (*p && *p != ' ' && *p != '\t')
		p++;
	if (*p)
		*p++ = '\0';
	return p;
}

static int files_list(const char *path)
{
	char full[FILES_PATH_MAX];
	char name[64];
	struct ironos_stat info;
	unsigned long index = 0;
	int shown = 0;

	files_join(full, sizeof(full), path);
	rt_printf("files: %s\n", full);
	for (;;) {
		long result = ironos_readdir(full, index, name, sizeof(name));

		if (result < 0) {
			if (!index)
				rt_puts("files: cannot read directory\n");
			break;
		}
		if (result == 0)
			break;
		index++;
		if (!rt_strcmp(name, ".") || !rt_strcmp(name, ".."))
			continue;
		{
			char child[FILES_PATH_MAX];
			size_t used;

			rt_strncpy(child, full, sizeof(child) - 1);
			child[sizeof(child) - 1] = '\0';
			used = rt_strlen(child);
			if (used && child[used - 1] != '/' && used + 1 < sizeof(child))
				rt_strcpy(child + used++, "/");
			rt_strncpy(child + used, name, sizeof(child) - used - 1);
			child[sizeof(child) - 1] = '\0';
			if (ironos_stat(child, &info) < 0)
				info.mode = 0;
		}
		if ((info.mode & 0170000) == 0040000)
			rt_printf("  d  %6lu  %s/\n", (unsigned long)info.size,
				  name);
		else
			rt_printf("  -  %6lu  %s\n", (unsigned long)info.size,
				  name);
		shown++;
	}
	rt_printf("files: %d entries\n", shown);
	return 0;
}

static void files_help(void)
{
	rt_puts("commands:\n");
	rt_puts("  ls [path]       list directory\n");
	rt_puts("  cd <path>       change directory\n");
	rt_puts("  pwd             print working directory\n");
	rt_puts("  mkdir <name>    create directory\n");
	rt_puts("  touch <name>    create empty file\n");
	rt_puts("  cat <file>      print file\n");
	rt_puts("  rm <name>       remove file\n");
	rt_puts("  rmdir <name>    remove empty directory\n");
	rt_puts("  mv <old> <new>  rename\n");
	rt_puts("  q               quit\n");
}

static int files_cat(const char *path)
{
	char full[FILES_PATH_MAX];
	char buffer[256];
	long handle;
	long n;

	files_join(full, sizeof(full), path);
	handle = ironos_file_open(full, IRONOS_OPEN_READ);
	if (handle < 0) {
		rt_puts("files: cannot open file\n");
		return -1;
	}
	while ((n = ironos_file_read(handle, buffer, sizeof(buffer))) > 0)
		rt_write(buffer, (size_t)n);
	(void)ironos_file_close(handle);
	return 0;
}

int ironos_main(int argc, char **argv)
{
	char line[220];

	if (argc > 1)
		rt_strncpy(files_cwd, argv[1], sizeof(files_cwd) - 1);
	else if (ironos_getcwd(files_cwd, sizeof(files_cwd)) < 0)
		rt_strcpy(files_cwd, "/");
	files_cwd[sizeof(files_cwd) - 1] = '\0';
	files_list(0);
	for (;;) {
		char *command;
		char *arg1;
		char *arg2;
		long length;

		rt_puts(FILES_PROMPT);
		length = rt_getline(line, sizeof(line));
		if (length < 0)
			return 1;
		command = files_skip(line);
		if (!*command)
			continue;
		arg1 = files_next(command);
		arg1 = files_skip(arg1);
		arg2 = files_next(arg1);
		arg2 = files_skip(arg2);
		if (!rt_strcmp(command, "q"))
			break;
		if (!rt_strcmp(command, "h") || !rt_strcmp(command, "help")) {
			files_help();
		} else if (!rt_strcmp(command, "ls")) {
			files_list(arg1[0] ? arg1 : 0);
		} else if (!rt_strcmp(command, "pwd")) {
			rt_printf("%s\n", files_cwd);
		} else if (!rt_strcmp(command, "cd")) {
			char target[FILES_PATH_MAX];

			if (!arg1[0])
				files_join(target, sizeof(target), "/");
			else
				files_join(target, sizeof(target), arg1);
			if (ironos_chdir(target) < 0) {
				rt_puts("files: cd failed\n");
			} else if (ironos_getcwd(files_cwd, sizeof(files_cwd)) < 0) {
				rt_strcpy(files_cwd, "/");
			}
		} else if (!rt_strcmp(command, "mkdir") ||
			   !rt_strcmp(command, "touch") ||
			   !rt_strcmp(command, "cat") ||
			   !rt_strcmp(command, "rm") ||
			   !rt_strcmp(command, "rmdir")) {
			char full[FILES_PATH_MAX];

			if (!arg1[0]) {
				rt_printf("files: %s needs a name\n", command);
				continue;
			}
			files_join(full, sizeof(full), arg1);
			if (!rt_strcmp(command, "mkdir")) {
				if (ironos_mkdir(full) < 0)
					rt_puts("files: mkdir failed\n");
				else
					rt_printf("files: created %s\n", full);
			} else if (!rt_strcmp(command, "touch")) {
				long handle = ironos_file_open(full,
					IRONOS_OPEN_WRITE | IRONOS_OPEN_CREATE);

				if (handle < 0) {
					rt_puts("files: touch failed\n");
				} else {
					(void)ironos_file_close(handle);
					rt_printf("files: touched %s\n", full);
				}
			} else if (!rt_strcmp(command, "cat")) {
				files_cat(arg1);
			} else if (!rt_strcmp(command, "rm")) {
				if (ironos_unlink(full) < 0)
					rt_puts("files: rm failed\n");
				else
					rt_printf("files: removed %s\n", full);
			} else {
				if (ironos_rmdir(full) < 0)
					rt_puts("files: rmdir failed\n");
				else
					rt_printf("files: removed directory %s\n",
						  full);
			}
		} else if (!rt_strcmp(command, "mv")) {
			char oldpath[FILES_PATH_MAX];
			char newpath[FILES_PATH_MAX];

			if (!arg1[0] || !arg2[0]) {
				rt_puts("files: mv needs two names\n");
				continue;
			}
			files_join(oldpath, sizeof(oldpath), arg1);
			files_join(newpath, sizeof(newpath), arg2);
			if (ironos_rename(oldpath, newpath) < 0)
				rt_puts("files: mv failed\n");
			else
				rt_printf("files: renamed %s -> %s\n",
					  oldpath, newpath);
		} else {
			rt_puts("files: unknown command (h for help)\n");
		}
	}
	rt_puts("files: bye\n");
	return 0;
}