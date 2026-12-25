/* SPDX-License-Identifier: GPL-2.0 */
#include <ctype.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

void *memchr(const void *mem, int c, size_t n)
{
	const unsigned char *p = mem;
	unsigned char want = (unsigned char)c;

	while (n--) {
		if (*p == want)
			return (void *)p;
		p++;
	}
	return 0;
}

size_t strnlen(const char *s, size_t max)
{
	size_t n = 0;

	while (n < max && s[n])
		n++;
	return n;
}

char *strcat(char *dst, const char *src)
{
	char *out = dst;

	while (*dst)
		dst++;
	while ((*dst++ = *src++))
		;
	return out;
}

char *strncat(char *dst, const char *src, size_t n)
{
	char *out = dst;

	while (*dst)
		dst++;
	while (n-- && *src)
		*dst++ = *src++;
	*dst = '\0';
	return out;
}

char *strdup(const char *s)
{
	size_t n = strlen(s) + 1;
	char *out = malloc(n);

	if (out)
		memcpy(out, s, n);
	return out;
}

char *strndup(const char *s, size_t n)
{
	size_t len = strnlen(s, n);
	char *out = malloc(len + 1);

	if (!out)
		return 0;
	memcpy(out, s, len);
	out[len] = '\0';
	return out;
}

size_t strspn(const char *s, const char *accept)
{
	size_t n = 0;

	while (s[n] && strchr(accept, s[n]))
		n++;
	return n;
}

size_t strcspn(const char *s, const char *reject)
{
	size_t n = 0;

	while (s[n] && !strchr(reject, s[n]))
		n++;
	return n;
}

char *strpbrk(const char *s, const char *accept)
{
	while (*s) {
		if (strchr(accept, *s))
			return (char *)s;
		s++;
	}
	return 0;
}

char *strtok_r(char *s, const char *delim, char **save)
{
	char *start;
	char *end;

	if (!s)
		s = *save;
	if (!s)
		return 0;
	s += strspn(s, delim);
	if (!*s) {
		*save = s;
		return 0;
	}
	start = s;
	end = s + strcspn(s, delim);
	if (*end) {
		*end = '\0';
		*save = end + 1;
	} else {
		*save = end;
	}
	return start;
}

char *strtok(char *s, const char *delim)
{
	static char *save;

	return strtok_r(s, delim, &save);
}

int strcasecmp(const char *a, const char *b)
{
	while (*a && tolower((unsigned char)*a) == tolower((unsigned char)*b)) {
		a++;
		b++;
	}
	return tolower((unsigned char)*a) - tolower((unsigned char)*b);
}

int strncasecmp(const char *a, const char *b, size_t n)
{
	while (n && *a &&
	       tolower((unsigned char)*a) == tolower((unsigned char)*b)) {
		a++;
		b++;
		n--;
	}
	if (!n)
		return 0;
	return tolower((unsigned char)*a) - tolower((unsigned char)*b);
}

void bzero(void *mem, size_t n)
{
	memset(mem, 0, n);
}

char *strerror(int errnum)
{
	switch (errnum) {
	case 0: return "Success";
	case EPERM: return "Operation not permitted";
	case ENOENT: return "No such file or directory";
	case ESRCH: return "No such process";
	case EINTR: return "Interrupted system call";
	case EIO: return "Input/output error";
	case ENXIO: return "No such device or address";
	case E2BIG: return "Argument list too long";
	case ENOEXEC: return "Exec format error";
	case EBADF: return "Bad file descriptor";
	case ECHILD: return "No child processes";
	case EAGAIN: return "Resource temporarily unavailable";
	case ENOMEM: return "Cannot allocate memory";
	case EACCES: return "Permission denied";
	case EFAULT: return "Bad address";
	case EBUSY: return "Device or resource busy";
	case EEXIST: return "File exists";
	case EXDEV: return "Invalid cross-device link";
	case ENODEV: return "No such device";
	case ENOTDIR: return "Not a directory";
	case EISDIR: return "Is a directory";
	case EINVAL: return "Invalid argument";
	case ENFILE: return "Too many open files in system";
	case EMFILE: return "Too many open files";
	case ENOTTY: return "Inappropriate ioctl for device";
	case EFBIG: return "File too large";
	case ENOSPC: return "No space left on device";
	case ESPIPE: return "Illegal seek";
	case EROFS: return "Read-only file system";
	case EPIPE: return "Broken pipe";
	case ERANGE: return "Numerical result out of range";
	case ENOSYS: return "Function not implemented";
	case ETIMEDOUT: return "Connection timed out";
	case ECONNREFUSED: return "Connection refused";
	case EHOSTUNREACH: return "No route to host";
	case EALREADY: return "Operation already in progress";
	case EINPROGRESS: return "Operation now in progress";
	case EOVERFLOW: return "Value too large for defined data type";
	default: return "Unknown error";
	}
}

char *strerror_r(int errnum, char *buf, size_t buflen)
{
	const char *msg = strerror(errnum);
	size_t n;

	if (!buf || !buflen)
		return buf;
	n = strlen(msg);
	if (n >= buflen)
		n = buflen - 1;
	memcpy(buf, msg, n);
	buf[n] = 0;
	return buf;
}

int strcoll(const char *a, const char *b)
{
	return strcmp(a, b);
}

int strcoll_l(const char *a, const char *b, locale_t loc)
{
	(void)loc;
	return strcmp(a, b);
}

size_t strxfrm(char *dst, const char *src, size_t n)
{
	size_t len = strlen(src);

	if (n) {
		size_t copy = len < n - 1 ? len : n - 1;

		memcpy(dst, src, copy);
		dst[copy] = 0;
	}
	return len;
}

size_t strxfrm_l(char *dst, const char *src, size_t n, locale_t loc)
{
	(void)loc;
	return strxfrm(dst, src, n);
}

void explicit_bzero(void *mem, size_t n)
{
	if (!mem || !n)
		return;
	memset(mem, 0, n);
	__asm__ volatile("" : : "r"(mem) : "memory");
}

size_t strlcpy(char *dst, const char *src, size_t size)
{
	size_t len = strlen(src);

	if (size) {
		size_t copy = len >= size ? size - 1 : len;

		memcpy(dst, src, copy);
		dst[copy] = '\0';
	}
	return len;
}

size_t strlcat(char *dst, const char *src, size_t size)
{
	size_t dlen = strnlen(dst, size);
	size_t slen = strlen(src);

	if (dlen == size)
		return size + slen;
	if (slen < size - dlen) {
		memcpy(dst + dlen, src, slen + 1);
	} else if (size - dlen) {
		memcpy(dst + dlen, src, size - dlen - 1);
		dst[size - 1] = '\0';
	}
	return dlen + slen;
}

void *memmem(const void *haystack, size_t haystacklen,
	     const void *needle, size_t needlelen)
{
	const unsigned char *h = haystack;
	const unsigned char *n = needle;
	size_t i;

	if (!needlelen)
		return (void *)haystack;
	if (needlelen > haystacklen)
		return 0;
	for (i = 0; i + needlelen <= haystacklen; i++) {
		if (h[i] == n[0] && !memcmp(h + i, n, needlelen))
			return (void *)(h + i);
	}
	return 0;
}
