/* SPDX-License-Identifier: GPL-2.0 */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

int fseeko(FILE *stream, long offset, int whence)
{
	return fseek(stream, offset, whence);
}

long ftello(FILE *stream)
{
	return ftell(stream);
}

int fgetpos(FILE *stream, fpos_t *pos)
{
	long off;

	if (!pos) {
		errno = EINVAL;
		return -1;
	}
	off = ftell(stream);
	if (off < 0)
		return -1;
	*pos = (fpos_t)off;
	return 0;
}

int fsetpos(FILE *stream, const fpos_t *pos)
{
	if (!pos) {
		errno = EINVAL;
		return -1;
	}
	return fseek(stream, (long)*pos, SEEK_SET);
}

void setbuf(FILE *stream, char *buf)
{
	(void)stream;
	(void)buf;
}

ssize_t getdelim(char **lineptr, size_t *n, int delim, FILE *stream)
{
	size_t used = 0;
	int c;

	if (!lineptr || !n || !stream) {
		errno = EINVAL;
		return -1;
	}
	if (!*lineptr || !*n) {
		size_t cap = 128;
		char *buf = malloc(cap);

		if (!buf) {
			errno = ENOMEM;
			return -1;
		}
		free(*lineptr);
		*lineptr = buf;
		*n = cap;
	}
	for (;;) {
		c = fgetc(stream);
		if (c == EOF) {
			if (used == 0)
				return -1;
			break;
		}
		if (used + 2 > *n) {
			size_t cap = *n * 2;
			char *buf;

			if (cap <= used + 2)
				cap = used + 2 + 64;
			buf = realloc(*lineptr, cap);
			if (!buf) {
				errno = ENOMEM;
				return -1;
			}
			*lineptr = buf;
			*n = cap;
		}
		(*lineptr)[used++] = (char)c;
		if (c == delim)
			break;
	}
	(*lineptr)[used] = '\0';
	return (ssize_t)used;
}

ssize_t getline(char **lineptr, size_t *n, FILE *stream)
{
	return getdelim(lineptr, n, '\n', stream);
}

int vasprintf(char **out, const char *fmt, va_list ap)
{
	va_list copy;
	int len;
	char *buf;

	if (!out || !fmt) {
		errno = EINVAL;
		return -1;
	}
	va_copy(copy, ap);
	len = vsnprintf(0, 0, fmt, copy);
	va_end(copy);
	if (len < 0) {
		*out = 0;
		return -1;
	}
	buf = malloc((size_t)len + 1);
	if (!buf) {
		*out = 0;
		errno = ENOMEM;
		return -1;
	}
	va_copy(copy, ap);
	(void)vsnprintf(buf, (size_t)len + 1, fmt, copy);
	va_end(copy);
	*out = buf;
	return len;
}

int asprintf(char **out, const char *fmt, ...)
{
	va_list ap;
	int ret;

	va_start(ap, fmt);
	ret = vasprintf(out, fmt, ap);
	va_end(ap);
	return ret;
}

void flockfile(FILE *stream)
{
	(void)stream;
}

int ftrylockfile(FILE *stream)
{
	(void)stream;
	return 0;
}

void funlockfile(FILE *stream)
{
	(void)stream;
}

int getc_unlocked(FILE *stream)
{
	return fgetc(stream);
}

int putc_unlocked(int c, FILE *stream)
{
	return fputc(c, stream);
}
