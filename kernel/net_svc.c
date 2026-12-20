#include <kernel/printk.h>
/* SPDX-License-Identifier: GPL-2.0 */
#include <kernel/net_svc.h>
#include <kernel/errno.h>
#include <kernel/net.h>
#include <kernel/string.h>

static int split_tokens(const char *arg, char *copy, size_t size,
			char **argv, int max)
{
	int argc = 0;
	size_t n;

	if (!arg)
		arg = "";
	n = strlen(arg);
	if (n + 1 > size)
		return -ENAMETOOLONG;
	memcpy(copy, arg, n + 1);
	while (*copy && argc < max) {
		char *start;

		while (*copy == ' ' || *copy == '\t')
			*copy++ = '\0';
		if (!*copy)
			break;
		start = copy;
		while (*copy && *copy != ' ' && *copy != '\t')
			copy++;
		argv[argc++] = start;
	}
	return argc;
}

static int parse_u32(const char *text, u32 *out)
{
	u32 value = 0;

	if (!text || !*text)
		return -1;
	while (*text) {
		if (*text < '0' || *text > '9')
			return -1;
		value = value * 10 + (u32)(*text++ - '0');
	}
	*out = value;
	return 0;
}

static const char *join_from(char **argv, int argc, int start, char *out,
			     size_t size)
{
	size_t len = 0;
	int i;

	out[0] = '\0';
	for (i = start; i < argc; i++) {
		size_t n = strlen(argv[i]);

		if (len + n + 2 >= size)
			break;
		if (i > start)
			out[len++] = ' ';
		memcpy(out + len, argv[i], n);
		len += n;
		out[len] = '\0';
	}
	return out;
}

int netcmd_dispatch(const char *cmd, const char *arg, char *out, size_t outlen)
{
	char copy[512];
	char *argv[16];
	int argc;
	u32 ip, port, count;

	if (!cmd)
		return -EINVAL;
	argc = split_tokens(arg, copy, sizeof(copy), argv, 16);
	if (argc < 0)
		return argc;

	if (!strcmp(cmd, "dhcp")) {
		if (argc < 1)
			return -EINVAL;
		if (!strcmp(argv[0], "configure"))
			return net_dhcp_configure();
		if (!strcmp(argv[0], "renew"))
			return net_dhcp_renew();
		if (!strcmp(argv[0], "release"))
			return net_dhcp_release();
		return -EINVAL;
	}
	if (!strcmp(cmd, "ping")) {
		if (argc < 1 || net_parse_ip(argv[0], &ip) < 0)
			return -EINVAL;
		count = 4;
		if (argc > 1 && parse_u32(argv[1], &count) < 0)
			return -EINVAL;
		return net_ping(ip, count);
	}
	if (!strcmp(cmd, "route")) {
		net_route_show();
		return 0;
	}
	if (!strcmp(cmd, "udp")) {
		char text[240];
		u8 reply[400];
		int rlen;
		u32 rip;
		u16 rport;
		char ipbuf[24];

		if (argc < 3 || net_parse_ip(argv[0], &ip) < 0 ||
		    parse_u32(argv[1], &port) < 0 || port > 65535)
			return -EINVAL;
		join_from(argv, argc, 2, text, sizeof(text));
		net_udp_flush();
		if (net_udp_send(ip, (u16)port, 40001, text, strlen(text)) < 0)
			return -EIO;
		rlen = net_udp_recv(&rip, &rport, reply,
				    sizeof(reply) - 1, 2000);
		if (rlen < 0)
			return -ETIMEDOUT;
		reply[rlen] = '\0';
		net_format_ip(rip, ipbuf, sizeof(ipbuf));
		if (out && outlen)
			snprintf(out, outlen,
				 "udp: %d bytes from %s:%u: %s\n", rlen,
				 ipbuf, (unsigned int)rport, (char *)reply);
		return 0;
	}
	if (!strcmp(cmd, "tcp")) {
		char text[240];
		u8 reply[600];
		int rlen;

		if (argc < 3 || net_parse_ip(argv[0], &ip) < 0 ||
		    parse_u32(argv[1], &port) < 0 || port > 65535)
			return -EINVAL;
		join_from(argv, argc, 2, text, sizeof(text));
		rlen = net_tcp_request(ip, (u16)port, text, strlen(text), reply,
				       sizeof(reply) - 1, 3000);
		if (rlen < 0)
			return -EIO;
		reply[rlen] = '\0';
		if (out && outlen)
			snprintf(out, outlen, "tcp: %d bytes received: %s\n",
				 rlen, (char *)reply);
		return 0;
	}
	if (!strcmp(cmd, "dns")) {
		char ipbuf[24];

		if (argc < 1)
			return -EINVAL;
		if (net_dns_lookup(argv[0], &ip, 3000) < 0)
			return -ENOENT;
		net_format_ip(ip, ipbuf, sizeof(ipbuf));
		if (out && outlen)
			snprintf(out, outlen, "dns: %s -> %s\n", argv[0], ipbuf);
		return 0;
	}
	return -EINVAL;
}