/* SPDX-License-Identifier: GPL-2.0 */
#include "posix-internal.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

struct posix_dir {
	char *path;
	unsigned long index;
	int fd;
	struct dirent ent;
};

DIR *opendir(const char *path)
{
	int fd;
	DIR *dir;
	int saved;

	if (!path) {
		errno = EFAULT;
		return 0;
	}
	fd = open(path, O_RDONLY | O_DIRECTORY);
	if (fd < 0)
		return 0;
	dir = fdopendir(fd);
	if (!dir) {
		saved = errno;
		(void)close(fd);
		errno = saved;
		return 0;
	}
	return dir;
}

DIR *fdopendir(int fd)
{
	long handle = 0;
	const char *path;
	DIR *dir;

	if (posix_fd_kind(fd, &handle) != POSIX_FD_DIR) {
		errno = EBADF;
		return 0;
	}
	path = posix_dir_path(handle);
	if (!path) {
		errno = EBADF;
		return 0;
	}
	dir = calloc(1, sizeof(*dir));
	if (!dir) {
		errno = ENOMEM;
		return 0;
	}
	dir->path = strdup(path);
	if (!dir->path) {
		free(dir);
		errno = ENOMEM;
		return 0;
	}
	dir->fd = fd;
	return dir;
}

struct dirent *readdir(DIR *dir)
{
	long ret;

	if (!dir) {
		errno = EBADF;
		return 0;
	}
	memset(&dir->ent, 0, sizeof(dir->ent));
	ret = ironos_readdir(dir->path, dir->index, dir->ent.d_name,
			     sizeof(dir->ent.d_name));
	if (ret <= 0) {
		if (ret < 0) {
			errno = (int)(-ret);
			return 0;
		}
		return 0;
	}
	dir->index++;
	dir->ent.d_ino = dir->index;
	dir->ent.d_reclen = (unsigned short)sizeof(struct dirent);
	dir->ent.d_type = DT_UNKNOWN;
	return &dir->ent;
}

int closedir(DIR *dir)
{
	if (!dir) {
		errno = EBADF;
		return -1;
	}
	if (dir->fd >= 0) {
		int fd = dir->fd;

		dir->fd = -1;
		(void)close(fd);
	}
	free(dir->path);
	free(dir);
	return 0;
}

void rewinddir(DIR *dir)
{
	if (dir)
		dir->index = 0;
}

int dirfd(DIR *dir)
{
	if (!dir || dir->fd < 0) {
		errno = EINVAL;
		return -1;
	}
	return dir->fd;
}

int alphasort(const struct dirent **a, const struct dirent **b)
{
	return strcmp((*a)->d_name, (*b)->d_name);
}

int scandir(const char *path, struct dirent ***list,
	    int (*filter)(const struct dirent *),
	    int (*compare)(const struct dirent **, const struct dirent **))
{
	DIR *dir = opendir(path);
	struct dirent **items = 0;
	size_t count = 0;
	size_t cap = 0;
	struct dirent *ent;

	if (!dir)
		return -1;
	while ((ent = readdir(dir)) != 0) {
		struct dirent *copy;

		if (filter && !filter(ent))
			continue;
		if (count == cap) {
			size_t ncap = cap ? cap * 2 : 8;
			struct dirent **next = realloc(items, ncap * sizeof(*items));

			if (!next)
				goto nomem;
			items = next;
			cap = ncap;
		}
		copy = malloc(sizeof(*copy));
		if (!copy)
			goto nomem;
		memcpy(copy, ent, sizeof(*copy));
		items[count++] = copy;
	}
	(void)closedir(dir);
	if (compare)
		qsort(items, count, sizeof(*items),
		      (int (*)(const void *, const void *))compare);
	*list = items;
	return (int)count;
nomem:
	(void)closedir(dir);
	for (size_t i = 0; i < count; i++)
		free(items[i]);
	free(items);
	errno = ENOMEM;
	return -1;
}
