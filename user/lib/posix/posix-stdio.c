/* SPDX-License-Identifier: GPL-2.0 */
#include "posix-internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>

struct posix_file {
	int fd;
	int eof;
	int err;
	int ungot;
	int append;
	int owns_fd;
};

static struct posix_file std_files[3] = {
	{ 0, 0, 0, -1, 0, 0 },
	{ 1, 0, 0, -1, 0, 0 },
	{ 2, 0, 0, -1, 0, 0 },
};

FILE *stdin = &std_files[0];
FILE *stdout = &std_files[1];
FILE *stderr = &std_files[2];

static FILE *file_new(int fd, int append)
{
	FILE *f = calloc(1, sizeof(*f));

	if (!f)
		return 0;
	f->fd = fd;
	f->ungot = -1;
	f->append = append;
	f->owns_fd = 1;
	return f;
}

FILE *fdopen(int fd, const char *mode)
{
	int append = 0;

	if (!mode) {
		errno = EINVAL;
		return 0;
	}
	if (mode[0] == 'a') {
		append = 1;
		(void)lseek(fd, 0, SEEK_END);
	}
	return file_new(fd, append);
}

FILE *fopen(const char *path, const char *mode)
{
	int flags;
	int plus;
	int append = 0;
	int fd;

	if (!path || !mode) {
		errno = EINVAL;
		return 0;
	}
	plus = strchr(mode, '+') != 0;
	if (mode[0] == 'r') {
		flags = plus ? O_RDWR : O_RDONLY;
	} else if (mode[0] == 'w') {
		flags = (plus ? O_RDWR : O_WRONLY) | O_CREAT | O_TRUNC;
	} else if (mode[0] == 'a') {
		flags = (plus ? O_RDWR : O_WRONLY) | O_CREAT;
		append = 1;
	} else {
		errno = EINVAL;
		return 0;
	}
	fd = open(path, flags, 0644);
	if (fd < 0)
		return 0;
	if (append)
		(void)lseek(fd, 0, SEEK_END);
	{
		FILE *f = file_new(fd, append);

		if (!f) {
			close(fd);
			return 0;
		}
		return f;
	}
}

int fclose(FILE *stream)
{
	int ret = 0;

	if (!stream)
		return EOF;
	if (stream->owns_fd) {
		if (close(stream->fd) < 0)
			ret = EOF;
		free(stream);
	}
	return ret;
}

size_t fread(void *ptr, size_t size, size_t items, FILE *stream)
{
	size_t total;
	size_t done = 0;
	unsigned char *out = ptr;

	if (!stream || !size || !items)
		return 0;
	if (items > (~(size_t)0) / size) {
		errno = EOVERFLOW;
		stream->err = 1;
		return 0;
	}
	total = size * items;
	if (stream->ungot >= 0) {
		out[done++] = (unsigned char)stream->ungot;
		stream->ungot = -1;
	}
	while (done < total) {
		ssize_t n = read(stream->fd, out + done, total - done);

		if (n < 0) {
			stream->err = 1;
			break;
		}
		if (n == 0) {
			stream->eof = 1;
			break;
		}
		done += (size_t)n;
	}
	return done / size;
}

size_t fwrite(const void *ptr, size_t size, size_t items, FILE *stream)
{
	size_t total;
	size_t done = 0;
	const unsigned char *in = ptr;

	if (!stream || !size || !items)
		return 0;
	if (items > (~(size_t)0) / size) {
		errno = EOVERFLOW;
		stream->err = 1;
		return 0;
	}
	total = size * items;
	if (stream->append)
		(void)lseek(stream->fd, 0, SEEK_END);
	while (done < total) {
		ssize_t n = write(stream->fd, in + done, total - done);

		if (n <= 0) {
			stream->err = 1;
			break;
		}
		done += (size_t)n;
	}
	return done / size;
}

int fseek(FILE *stream, long offset, int whence)
{
	if (!stream)
		return -1;
	stream->ungot = -1;
	if (lseek(stream->fd, offset, whence) < 0)
		return -1;
	stream->eof = 0;
	return 0;
}

long ftell(FILE *stream)
{
	if (!stream)
		return -1;
	return (long)lseek(stream->fd, 0, SEEK_CUR);
}

void rewind(FILE *stream)
{
	if (!stream)
		return;
	(void)fseek(stream, 0, SEEK_SET);
	stream->err = 0;
	stream->eof = 0;
}

int fflush(FILE *stream)
{
	(void)stream;
	return 0;
}

int feof(FILE *stream) { return stream ? stream->eof : 0; }
int ferror(FILE *stream) { return stream ? stream->err : 0; }

void clearerr(FILE *stream)
{
	if (!stream)
		return;
	stream->eof = 0;
	stream->err = 0;
}

int fileno(FILE *stream)
{
	return stream ? stream->fd : -1;
}

int fgetc(FILE *stream)
{
	unsigned char c;
	ssize_t n;

	if (!stream)
		return EOF;
	if (stream->ungot >= 0) {
		int c2 = stream->ungot;

		stream->ungot = -1;
		return c2;
	}
	n = read(stream->fd, &c, 1);
	if (n == 1)
		return c;
	if (n == 0)
		stream->eof = 1;
	else
		stream->err = 1;
	return EOF;
}

int getc(FILE *stream)
{
	return fgetc(stream);
}

int ungetc(int c, FILE *stream)
{
	if (!stream || c == EOF)
		return EOF;
	stream->ungot = (unsigned char)c;
	stream->eof = 0;
	return (unsigned char)c;
}

int fputc(int c, FILE *stream)
{
	unsigned char ch = (unsigned char)c;

	return fwrite(&ch, 1, 1, stream) == 1 ? ch : EOF;
}

int putc(int c, FILE *stream)
{
	return fputc(c, stream);
}

char *fgets(char *buf, int size, FILE *stream)
{
	int n = 0;

	if (!buf || size <= 0 || !stream)
		return 0;
	while (n + 1 < size) {
		int c = fgetc(stream);

		if (c == EOF) {
			if (!n)
				return 0;
			break;
		}
		buf[n++] = (char)c;
		if (c == '\n')
			break;
	}
	buf[n] = '\0';
	return buf;
}

int fputs(const char *text, FILE *stream)
{
	size_t len = strlen(text);

	return fwrite(text, 1, len, stream) == len ? 0 : EOF;
}

int putchar(int c)
{
	return fputc(c, stdout);
}

int getchar(void)
{
	return fgetc(stdin);
}

int puts(const char *text)
{
	if (fputs(text, stdout) == EOF)
		return EOF;
	return putchar('\n') == EOF ? EOF : 0;
}

int setvbuf(FILE *stream, char *buf, int mode, size_t size)
{
	(void)stream;
	(void)buf;
	(void)mode;
	(void)size;
	return 0;
}

int remove(const char *path)
{
	return unlink(path);
}

int rename(const char *oldpath, const char *newpath)
{
	return (int)posix_ret(ironos_rename(oldpath, newpath));
}

int renameat(int olddirfd, const char *oldpath, int newdirfd,
	     const char *newpath)
{
	char oldres[1024];
	char newres[1024];

	if (posix_at_path(olddirfd, oldpath, oldres, sizeof(oldres)) < 0)
		return -1;
	if (posix_at_path(newdirfd, newpath, newres, sizeof(newres)) < 0)
		return -1;
	return rename(oldres, newres);
}

void perror(const char *prefix)
{
	char buf[64];
	size_t n = 0;
	int e = errno;
	int fd = 2;

	if (prefix && *prefix) {
		(void)write(fd, prefix, strlen(prefix));
		(void)write(fd, ": ", 2);
	}
	if (e == 0) {
		(void)write(fd, "Success\n", 8);
		return;
	}
	buf[n++] = 'e';
	buf[n++] = 'r';
	buf[n++] = 'r';
	buf[n++] = 'o';
	buf[n++] = 'r';
	buf[n++] = ' ';
	if (e < 0) {
		buf[n++] = '-';
		e = -e;
	}
	{
		char digits[12];
		int d = 0;

		do {
			digits[d++] = (char)('0' + e % 10);
			e /= 10;
		} while (e);
		while (d--)
			buf[n++] = digits[d];
	}
	buf[n++] = '\n';
	(void)write(fd, buf, n);
}
