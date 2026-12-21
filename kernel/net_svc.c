#include <kernel/printk.h>
/* SPDX-License-Identifier: GPL-2.0 */
#include <kernel/net_svc.h>
#include <kernel/errno.h>
#include <kernel/firewall.h>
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


static int parse_fw_proto(const char *text, u8 *proto)
{
	if (!strcmp(text, "any"))
		*proto = NET_FW_PROTO_ANY;
	else if (!strcmp(text, "tcp"))
		*proto = NET_FW_PROTO_TCP;
	else if (!strcmp(text, "udp"))
		*proto = NET_FW_PROTO_UDP;
	else if (!strcmp(text, "icmp"))
		*proto = NET_FW_PROTO_ICMP;
	else if (!strcmp(text, "icmpv6"))
		*proto = NET_FW_PROTO_ICMPV6;
	else
		return -1;
	return 0;
}

static int fw_dispatch(int argc, char **argv, char *out, size_t outlen)
{
	if (argc < 1)
		return -EINVAL;
	if (!strcmp(argv[0], "list")) {
		if (out && outlen)
			net_fw_format(out, outlen);
		return 0;
	}
	if (!strcmp(argv[0], "clear")) {
		net_fw_clear();
		if (out && outlen)
			net_fw_format(out, outlen);
		return 0;
	}
	if (!strcmp(argv[0], "del")) {
		u32 index;

		if (argc < 2 || parse_u32(argv[1], &index) < 0 ||
		    net_fw_delete((int)index) < 0)
			return -EINVAL;
		if (out && outlen)
			net_fw_format(out, outlen);
		return 0;
	}
	if (!strcmp(argv[0], "add")) {
		int action;
		u8 proto;
		u32 src_ip = 0;
		u32 src_mask = 0;
		int family = 0;
		u32 port = 0;

		if (argc < 5)
			return -EINVAL;
		if (!strcmp(argv[1], "deny"))
			action = NET_FW_DENY;
		else if (!strcmp(argv[1], "allow"))
			action = NET_FW_ALLOW;
		else
			return -EINVAL;
		if (parse_fw_proto(argv[2], &proto) < 0)
			return -EINVAL;
		if (strcmp(argv[3], "any")) {
			char ip_text[32];
			const char *slash = strchr(argv[3], '/');
			u32 prefix = 32;
			size_t n = slash ? (size_t)(slash - argv[3]) : strlen(argv[3]);

			if (n >= sizeof(ip_text))
				return -EINVAL;
			memcpy(ip_text, argv[3], n);
			ip_text[n] = '\0';
			if (slash && (parse_u32(slash + 1, &prefix) < 0 ||
				      prefix > 32))
				return -EINVAL;
			if (net_parse_ip(ip_text, &src_ip) < 0)
				return -EINVAL;
			src_mask = prefix == 32 ? 0xffffffffu : ((1u << prefix) - 1);
			family = 4;
		}
		if (strcmp(argv[4], "any")) {
			if (parse_u32(argv[4], &port) < 0 || port > 65535)
				return -EINVAL;
		}
		if (net_fw_add(action, proto, src_ip, src_mask, family,
			       (u16)port) < 0)
			return -ENOSPC;
		if (out && outlen)
			net_fw_format(out, outlen);
		return 0;
	}
	return -EINVAL;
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
	if (!strcmp(cmd, "tcpstream")) {
		static u8 tx[60000];
		static u8 rx[60000];
		u32 total;
		u32 got = 0;
		int id;

		if (argc < 3 || net_parse_ip(argv[0], &ip) < 0 ||
		    parse_u32(argv[1], &port) < 0 || port > 65535 ||
		    parse_u32(argv[2], &total) < 0 || !total || total > 60000)
			return -EINVAL;
		for (u32 i = 0; i < total; i++)
			tx[i] = (u8)(i * 31 + 7);
		id = net_tcp_open(ip, (u16)port, 3000);
		if (id < 0)
			return -EIO;
		if (net_tcp_send(id, tx, total) < 0) {
			net_tcp_close(id);
			return -EIO;
		}
		while (got < total) {
			int n = net_tcp_recv(id, rx, total - got, 5000);

			if (n <= 0) {
				net_tcp_close(id);
				return -ETIMEDOUT;
			}
			for (int i = 0; i < n; i++) {
				if (rx[i] != tx[got + (u32)i]) {
					net_tcp_close(id);
					return -EIO;
				}
			}
			got += (u32)n;
		}
		net_tcp_close(id);
		if (out && outlen)
			snprintf(out, outlen, "tcpstream: %u bytes echoed\n",
				 total);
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
	if (!strcmp(cmd, "fw"))
		return fw_dispatch(argc, argv, out, outlen);
	if (!strcmp(cmd, "dns6")) {
		char buf[64];
		u8 addr6[16];

		if (argc < 1)
			return -EINVAL;
		if (net_dns_lookup6(argv[0], addr6, 3000) < 0)
			return -ENOENT;
		net_ipv6_format(addr6, buf, sizeof(buf));
		if (out && outlen)
			snprintf(out, outlen, "dns6: %s -> %s\n", argv[0], buf);
		return 0;
	}
	return -EINVAL;
}