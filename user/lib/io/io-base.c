/* SPDX-License-Identifier: GPL-2.0 */
#include <stdarg.h>
#include <ironos/native.h>
#include <ironos/io/io.h>

/* ---- libc bits / io_print / io_panic ---- */
static char printk_buf[1024];

int vsnprintf(char *buf, size_t size, const char *fmt, va_list args);

int io_print(const char *fmt, ...)
{
	va_list ap;
	int n;

	va_start(ap, fmt);
	n = vsnprintf(printk_buf, sizeof(printk_buf), fmt, ap);
	va_end(ap);
	if (n > 0) {
		size_t len = (size_t)n;

		if (len >= sizeof(printk_buf))
			len = sizeof(printk_buf) - 1;
		ironos_write(printk_buf, len);
	}
	return n;
}

int printf(const char *fmt, ...)
{
	va_list ap;
	char buf[512];
	int n;

	va_start(ap, fmt);
	n = vsnprintf(buf, sizeof(buf), fmt, ap);
	va_end(ap);
	if (n > 0)
		ironos_write(buf, (size_t)n < sizeof(buf) ? (size_t)n :
			     sizeof(buf) - 1);
	return n;
}

void io_panic(const char *fmt, ...)
{
	va_list ap;

	va_start(ap, fmt);
	(void)vsnprintf(printk_buf, sizeof(printk_buf), fmt, ap);
	va_end(ap);
	io_print("panic: %s\n", printk_buf);
	ironos_exit_code(127);
	for (;;)
		;
}

size_t strnlen(const char *s, size_t max)
{
	size_t n = 0;

	while (n < max && s && s[n])
		n++;
	return n;
}

char *strchr(const char *s, int c)
{
	if (!s)
		return NULL;
	for (;; s++) {
		if (*s == (char)c)
			return (char *)s;
		if (!*s)
			return NULL;
	}
}

char *strrchr(const char *s, int c)
{
	const char *last = NULL;

	if (!s)
		return NULL;
	for (;; s++) {
		if (*s == (char)c)
			last = s;
		if (!*s)
			return (char *)last;
	}
}

char *strstr(const char *haystack, const char *needle)
{
	size_t n;

	if (!haystack || !needle)
		return NULL;
	n = strlen(needle);
	if (!n)
		return (char *)haystack;
	for (; *haystack; haystack++)
		if (!strncmp(haystack, needle, n))
			return (char *)haystack;
	return NULL;
}

char *strcat(char *dest, const char *src)
{
	strcpy(dest + strlen(dest), src);
	return dest;
}

char *strncat(char *dest, const char *src, size_t count)
{
	char *d = dest + strlen(dest);

	while (count-- && *src)
		*d++ = *src++;
	*d = '\0';
	return dest;
}

char *strdup(const char *s)
{
	size_t n = strlen(s) + 1;
	char *copy = io_mem_alloc(n);

	if (copy)
		memcpy(copy, s, n);
	return copy;
}

const char *strerror(int err)
{
	if (err < 0)
		err = -err;
	switch (err) {
	case 0: return "ok";
	case EPERM: return "operation not permitted";
	case ENOENT: return "no such file or directory";
	case EIO: return "i/o error";
	case EBADF: return "bad file descriptor";
	case ENOMEM: return "out of memory";
	case EACCES: return "permission denied";
	case EFAULT: return "bad address";
	case EEXIST: return "file exists";
	case ENOTDIR: return "not a directory";
	case EISDIR: return "is a directory";
	case EINVAL: return "invalid argument";
	case ENOSPC: return "no space left on device";
	case ENAMETOOLONG: return "name too long";
	case ENOTSUP: return "not supported";
	case ENODEV: return "no such device";
	case ETIMEDOUT: return "timed out";
	case EINTR: return "interrupted";
	case E2BIG: return "argument list too long";
	case EAGAIN: return "try again";
	case EBUSY: return "busy";
	case EROFS: return "read-only filesystem";
	case ENOSYS: return "function not implemented";
	default: return "error";
	}
}
