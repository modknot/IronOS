/* SPDX-License-Identifier: GPL-2.0 */
#include <ironos/io/string.h>
#include <ironos/io/types.h>

void *memcpy(void *dest, const void *src, size_t count)
{
	u8 *d = dest;
	const u8 *s = src;

	while (count--)
		*d++ = *s++;

	return dest;
}

void *memmove(void *dest, const void *src, size_t count)
{
	u8 *d = dest;
	const u8 *s = src;

	if (d < s) {
		while (count--)
			*d++ = *s++;
	} else {
		d += count;
		s += count;
		while (count--)
			*d-- = *s--;
	}

	return dest;
}

void *memset(void *dest, int c, size_t count)
{
	u8 *d = dest;

	while (count--)
		*d++ = (u8)c;

	return dest;
}

int memcmp(const void *a, const void *b, size_t count)
{
	const u8 *pa = a;
	const u8 *pb = b;

	while (count--) {
		if (*pa != *pb)
			return (int)*pa - (int)*pb;
		pa++;
		pb++;
	}

	return 0;
}

size_t strlen(const char *s)
{
	const char *p = s;

	while (*p)
		p++;

	return (size_t)(p - s);
}

size_t strnlen(const char *s, size_t maxlen)
{
	size_t len = 0;

	while (len < maxlen && s[len])
		len++;

	return len;
}

char *strcpy(char *dest, const char *src)
{
	char *d = dest;

	while ((*d++ = *src++))
		;

	return dest;
}

char *strncpy(char *dest, const char *src, size_t count)
{
	char *d = dest;

	while (count && (*d++ = *src++))
		count--;

	while (count--)
		*d++ = '\0';

	return dest;
}

int strcmp(const char *a, const char *b)
{
	while (*a && *a == *b) {
		a++;
		b++;
	}

	return (int)(unsigned char)*a - (int)(unsigned char)*b;
}

int strncmp(const char *a, const char *b, size_t count)
{
	while (count && *a && *a == *b) {
		a++;
		b++;
		count--;
	}

	if (!count)
		return 0;

	return (int)(unsigned char)*a - (int)(unsigned char)*b;
}

char *strchr(const char *s, int c)
{
	for (; *s; s++)
		if (*s == (char)c)
			return (char *)s;

	return NULL;
}

char *strrchr(const char *s, int c)
{
	const char *last = NULL;

	for (; *s; s++)
		if (*s == (char)c)
			last = s;

	return (char *)last;
}

char *strstr(const char *haystack, const char *needle)
{
	size_t len;

	if (!*needle)
		return (char *)haystack;

	len = strlen(needle);
	for (; *haystack; haystack++)
		if (!strncmp(haystack, needle, len))
			return (char *)haystack;

	return NULL;
}

char *strcat(char *dest, const char *src)
{
	char *d = dest;

	while (*d)
		d++;

	strcpy(d, src);

	return dest;
}

char *strncat(char *dest, const char *src, size_t count)
{
	char *d = dest;

	while (*d)
		d++;

	while (count-- && *src)
		*d++ = *src++;

	*d = '\0';

	return dest;
}
