/* SPDX-License-Identifier: GPL-2.0 */
#include <arpa/inet.h>
#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>

uint16_t htons(uint16_t value)
{
	return (uint16_t)((value << 8) | (value >> 8));
}

uint16_t ntohs(uint16_t value)
{
	return htons(value);
}

uint32_t htonl(uint32_t value)
{
	return ((value & 0x000000ffU) << 24) |
	       ((value & 0x0000ff00U) << 8) |
	       ((value & 0x00ff0000U) >> 8) |
	       ((value & 0xff000000U) >> 24);
}

uint32_t ntohl(uint32_t value)
{
	return htonl(value);
}

static int parse_v4(const char *text, unsigned char out[4])
{
	int part = 0;

	while (part < 4) {
		unsigned int v = 0;
		int digits = 0;

		if (*text < '0' || *text > '9')
			return -1;
		while (*text >= '0' && *text <= '9') {
			v = v * 10 + (unsigned int)(*text - '0');
			if (v > 255)
				return -1;
			text++;
			digits++;
			if (digits > 3)
				return -1;
		}
		out[part++] = (unsigned char)v;
		if (part == 4)
			break;
		if (*text != '.')
			return -1;
		text++;
	}
	return *text == '\0' ? 0 : -1;
}

static int parse_v6(const char *text, unsigned char out[16])
{
	unsigned short words[8];
	int n = 0;
	int gap = -1;
	const char *p = text;

	memset(words, 0, sizeof(words));
	if (p[0] == ':' && p[1] == ':') {
		gap = 0;
		p += 2;
		if (!*p) {
			memset(out, 0, 16);
			return 0;
		}
	} else if (p[0] == ':') {
		return -1;
	}
	while (*p) {
		unsigned int v = 0;
		int digits = 0;

		if (*p == ':') {
			p++;
			if (*p == ':') {
				if (gap >= 0)
					return -1;
				gap = n;
				p++;
				if (!*p)
					break;
			} else if (digits == 0 && n == 0) {
				return -1;
			}
			continue;
		}
		if (p[0] == '.' && 0)
			return -1;
		/* embedded IPv4 at end */
		if (strchr(p, '.')) {
			unsigned char v4[4];
			const char *end = p;
			char tmp[20];
			int len = 0;

			while (*end && *end != ':')
				end++;
			while (p < end && len < (int)sizeof(tmp) - 1)
				tmp[len++] = *p++;
			tmp[len] = '\0';
			if (n > 6 || parse_v4(tmp, v4) < 0)
				return -1;
			words[n++] = (unsigned short)((v4[0] << 8) | v4[1]);
			words[n++] = (unsigned short)((v4[2] << 8) | v4[3]);
			break;
		}
		while (isxdigit((unsigned char)*p) && digits < 4) {
			int d = *p >= '0' && *p <= '9' ? *p - '0' :
				(*p | 32) - 'a' + 10;

			v = (v << 4) | (unsigned int)d;
			p++;
			digits++;
		}
		if (!digits)
			return -1;
		if (*p && *p != ':')
			return -1;
		if (n >= 8)
			return -1;
		words[n++] = (unsigned short)v;
		if (*p == ':')
			p++;
		if (!*p)
			break;
	}
	if (gap < 0 && n != 8)
		return -1;
	if (gap >= 0) {
		int zeros = 8 - n;
		int i;

		if (zeros < 1)
			return -1;
		memmove(words + gap + zeros, words + gap,
			(size_t)(n - gap) * sizeof(words[0]));
		for (i = 0; i < zeros; i++)
			words[gap + i] = 0;
		n = 8;
	}
	for (int i = 0; i < 8; i++) {
		out[i * 2] = (unsigned char)(words[i] >> 8);
		out[i * 2 + 1] = (unsigned char)(words[i] & 0xff);
	}
	return 0;
}

int inet_pton(int family, const char *text, void *addr)
{
	unsigned char tmp[16];

	if (!text || !addr) {
		errno = EFAULT;
		return -1;
	}
	if (family == AF_INET) {
		if (parse_v4(text, tmp) < 0)
			return 0;
		memcpy(addr, tmp, 4);
		return 1;
	}
	if (family == AF_INET6) {
		if (parse_v6(text, tmp) < 0)
			return 0;
		memcpy(addr, tmp, 16);
		return 1;
	}
	errno = EAFNOSUPPORT;
	return -1;
}

int inet_aton(const char *text, struct in_addr *addr)
{
	unsigned char tmp[4];

	if (!text || !addr)
		return 0;
	if (parse_v4(text, tmp) < 0)
		return 0;
	memcpy(&addr->s_addr, tmp, 4);
	return 1;
}

in_addr_t inet_addr(const char *text)
{
	struct in_addr addr;

	if (!inet_aton(text, &addr))
		return INADDR_NONE;
	return addr.s_addr;
}

char *inet_ntoa(struct in_addr addr)
{
	static char buf[16];
	const unsigned char *p = (const unsigned char *)&addr.s_addr;

	snprintf(buf, sizeof(buf), "%u.%u.%u.%u", p[0], p[1], p[2], p[3]);
	return buf;
}

const char *inet_ntop(int family, const void *addr, char *buf, socklen_t len)
{
	if (!addr || !buf) {
		errno = EFAULT;
		return 0;
	}
	if (family == AF_INET) {
		const unsigned char *p = addr;
		int n = snprintf(buf, len, "%u.%u.%u.%u", p[0], p[1], p[2], p[3]);

		if (n < 0 || (socklen_t)n >= len) {
			errno = ENOSPC;
			return 0;
		}
		return buf;
	}
	if (family == AF_INET6) {
		const unsigned char *p = addr;
		unsigned short words[8];
		int best = -1;
		int best_len = 0;
		int i;
		int pos = 0;

		for (i = 0; i < 8; i++)
			words[i] = (unsigned short)((p[i * 2] << 8) | p[i * 2 + 1]);
		for (i = 0; i < 8;) {
			if (words[i] != 0) {
				i++;
				continue;
			}
			int start = i;

			while (i < 8 && words[i] == 0)
				i++;
			if (i - start > best_len) {
				best = start;
				best_len = i - start;
			}
		}
		if (best_len < 2)
			best = -1;
		for (i = 0; i < 8; i++) {
			if (i == best) {
				if (pos == 0 || buf[pos - 1] != ':')
					buf[pos++] = ':';
				buf[pos++] = ':';
				i += best_len - 1;
				continue;
			}
			int n = snprintf(buf + pos, len > (socklen_t)pos ? len - (socklen_t)pos : 0,
					 "%x", words[i]);

			if (n < 0 || (socklen_t)(pos + n) >= len) {
				errno = ENOSPC;
				return 0;
			}
			pos += n;
			if (i != 7)
				buf[pos++] = ':';
		}
		buf[pos] = '\0';
		return buf;
	}
	errno = EAFNOSUPPORT;
	return 0;
}
