/* SPDX-License-Identifier: GPL-2.0 */
#include <ironos/native.h>
#include <ironos/io/io.h>
#include "io_internal.h"

/* ---- networking wrappers ---- */
int net_ready(void)
{
	io_sysinfo_refresh();
	return !!(io_si_cache.flags & IO_SYSINFO_F_NET);
}

const char *net_device_name(void)
{
	io_sysinfo_refresh();
	if (!net_ready())
		return NULL;
	return io_si_cache.net_name[0] ? io_si_cache.net_name : "net0";
}

void net_get_mac(u8 mac[ETH_ALEN])
{
	io_sysinfo_refresh();
	memcpy(mac, io_si_cache.mac, ETH_ALEN);
}

u32 net_local_ip(void)
{
	io_sysinfo_refresh();
	return io_si_cache.ip;
}

u32 net_netmask(void)
{
	io_sysinfo_refresh();
	return io_si_cache.netmask;
}

u32 net_gateway_ip(void)
{
	io_sysinfo_refresh();
	return io_si_cache.gateway;
}

u32 net_dns_ip(void)
{
	io_sysinfo_refresh();
	return io_si_cache.dns;
}

u32 net_dhcp_lease_seconds(void)
{
	io_sysinfo_refresh();
	return io_si_cache.lease_seconds;
}

static struct net_stats stats_cache;

const struct net_stats *net_stats(void)
{
	io_sysinfo_refresh();
	memset(&stats_cache, 0, sizeof(stats_cache));
	stats_cache.rx_packets = io_si_cache.rx_packets;
	stats_cache.tx_packets = io_si_cache.tx_packets;
	stats_cache.rx_bytes = io_si_cache.rx_bytes;
	stats_cache.tx_bytes = io_si_cache.tx_bytes;
	stats_cache.rx_dropped = io_si_cache.rx_dropped;
	stats_cache.tx_errors = io_si_cache.tx_errors;
	return &stats_cache;
}

int net_parse_ip(const char *s, u32 *out)
{
	u32 part[4];
	int i;

	if (!s || !out)
		return -EINVAL;
	for (i = 0; i < 4; i++) {
		u32 v = 0;

		if (*s < '0' || *s > '9')
			return -EINVAL;
		while (*s >= '0' && *s <= '9') {
			v = v * 10 + (u32)(*s++ - '0');
			if (v > 255)
				return -EINVAL;
		}
		part[i] = v;
		if (i < 3) {
			if (*s != '.')
				return -EINVAL;
			s++;
		}
	}
	if (*s)
		return -EINVAL;
	*out = net_ip4((u8)part[0], (u8)part[1], (u8)part[2], (u8)part[3]);
	return 0;
}

void net_format_ip(u32 ip, char *buf, u32 size)
{
	if (!buf || !size)
		return;
	snprintf(buf, size, "%u.%u.%u.%u", (unsigned int)(ip & 0xff),
		 (unsigned int)((ip >> 8) & 0xff),
		 (unsigned int)((ip >> 16) & 0xff),
		 (unsigned int)((ip >> 24) & 0xff));
}

void net_print_info(void)
{
	char ipbuf[24], maskbuf[24], gwbuf[24], dnsbuf[24];
	u8 mac[ETH_ALEN];
	const struct net_stats *st;
	const char *name = net_device_name();

	if (!net_ready()) {
		io_print("net: no network device\n");
		return;
	}
	net_get_mac(mac);
	net_format_ip(net_local_ip(), ipbuf, sizeof(ipbuf));
	net_format_ip(net_netmask(), maskbuf, sizeof(maskbuf));
	net_format_ip(net_gateway_ip(), gwbuf, sizeof(gwbuf));
	net_format_ip(net_dns_ip(), dnsbuf, sizeof(dnsbuf));
	st = net_stats();
	io_print("net: %s mac %02x:%02x:%02x:%02x:%02x:%02x\n", name,
	       mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
	io_print("net: ip %s mask %s gw %s dns %s\n", ipbuf, maskbuf, gwbuf,
	       dnsbuf);
	io_print("net: rx %llu pkts %llu bytes, tx %llu pkts %llu bytes\n",
	       (unsigned long long)st->rx_packets,
	       (unsigned long long)st->rx_bytes,
	       (unsigned long long)st->tx_packets,
	       (unsigned long long)st->tx_bytes);
}

void net_print_stats(void)
{
	net_print_info();
}

int net_dhcp_configure(void)
{
	int r = (int)ironos_net_cmd(IO_NET_DHCP, "configure", NULL, 0);

	io_sysinfo_expire();
	return r;
}

int net_dhcp_renew(void)
{
	int r = (int)ironos_net_cmd(IO_NET_DHCP, "renew", NULL, 0);

	io_sysinfo_expire();
	return r;
}

int net_dhcp_release(void)
{
	int r = (int)ironos_net_cmd(IO_NET_DHCP, "release", NULL, 0);

	io_sysinfo_expire();
	return r;
}

int net_ping(u32 ip, u32 count)
{
	char ipbuf[24];
	char arg[64];

	net_format_ip(ip, ipbuf, sizeof(ipbuf));
	snprintf(arg, sizeof(arg), "%s %u", ipbuf, (unsigned int)count);
	return (int)ironos_net_cmd(IO_NET_PING, arg, NULL, 0);
}

int net_ping_ex(u32 ip, u32 count, u32 payload_len)
{
	(void)payload_len;
	return net_ping(ip, count);
}

void net_route_show(void)
{
	char out[1024];

	out[0] = '\0';
	if (ironos_net_cmd(IO_NET_ROUTE, "", out, sizeof(out)) == 0 &&
	    out[0])
		io_print("%s", out);
}

int net_tcp_open(u32 ip, u16 port, u32 timeout_ms)
{
	return (int)ironos_net_connect(ip, port, timeout_ms);
}

int net_tcp_send(int id, const void *data, u32 len)
{
	return (int)ironos_net_send(id, data, len);
}

int net_tcp_recv(int id, void *buf, u32 max, u32 timeout_ms)
{
	return (int)ironos_net_recv(id, buf, max, timeout_ms);
}

void net_tcp_close(int id)
{
	(void)ironos_net_close(id);
}

int net_tcp_request(u32 ip, u16 port, const void *req, u32 reqlen,
		    void *resp, u32 max, u32 timeout_ms)
{
	char ipbuf[24];
	char arg[320];
	char out[2048];
	char text[240];
	int fd;
	int n;
	int total = 0;

	if (req && reqlen) {
		u32 copy = reqlen;

		if (copy >= sizeof(text))
			copy = sizeof(text) - 1;
		memcpy(text, req, copy);
		text[copy] = '\0';
		net_format_ip(ip, ipbuf, sizeof(ipbuf));
		snprintf(arg, sizeof(arg), "%s %u %s", ipbuf,
			 (unsigned int)port, text);
		out[0] = '\0';
		if (ironos_net_cmd(IO_NET_TCP, arg, out, sizeof(out)) < 0)
			return -EIO;
		n = (int)strlen(out);
		if (n > (int)max)
			n = (int)max;
		memcpy(resp, out, (size_t)n);
		return n;
	}
	fd = (int)ironos_net_connect(ip, port, timeout_ms);
	if (fd < 0)
		return fd;
	n = (int)ironos_net_recv(fd, resp, max, timeout_ms);
	(void)ironos_net_close(fd);
	if (n <= 0)
		return n < 0 ? n : 0;
	total = n;
	return total;
}

int net_udp_send(u32 ip, u16 dport, u16 sport, const void *data, u32 len)
{
	(void)ip; (void)dport; (void)sport; (void)data; (void)len;
	return -ENOSYS;
}

int net_udp_recv(u32 *ip, u16 *port, void *buf, u32 max, u32 timeout_ms)
{
	(void)ip; (void)port; (void)buf; (void)max; (void)timeout_ms;
	return -ENOSYS;
}

void net_udp_flush(void)
{
}

int net_dns_lookup(const char *name, u32 *out_ip, u32 timeout_ms)
{
	(void)timeout_ms;
	if (!name || !out_ip)
		return -EINVAL;
	return (int)ironos_net_dns(name, (unsigned int *)out_ip);
}

int net_ipv6_parse(const char *text, u8 addr[16])
{
	u16 words[8];
	int nw = 0;
	int gap = -1;
	const char *p = text;

	memset(addr, 0, 16);
	if (!text)
		return -EINVAL;
	if (p[0] == ':' && p[1] == ':') {
		gap = 0;
		p += 2;
	}
	while (*p) {
		u32 v = 0;
		int digits = 0;

		if (*p == ':') {
			p++;
			if (*p == ':' && gap < 0) {
				gap = nw;
				p++;
				continue;
			}
			if (!*p)
				break;
		}
		while ((*p >= '0' && *p <= '9') ||
		       (*p >= 'a' && *p <= 'f') ||
		       (*p >= 'A' && *p <= 'F')) {
			char c = *p++;
			u32 d = c >= '0' && c <= '9' ? (u32)(c - '0') :
				(u32)((c | 32) - 'a' + 10);

			v = (v << 4) | d;
			digits++;
			if (digits > 4)
				return -EINVAL;
		}
		if (!digits || nw >= 8)
			return -EINVAL;
		words[nw++] = (u16)v;
		if (*p && *p != ':')
			return -EINVAL;
	}
	if (gap >= 0) {
		int zeros = 8 - nw;
		u8 tmp[16];
		int i, j = 0;

		if (zeros < 0)
			return -EINVAL;
		for (i = 0; i < gap; i++) {
			tmp[j++] = (u8)(words[i] >> 8);
			tmp[j++] = (u8)words[i];
		}
		for (i = 0; i < zeros; i++) {
			tmp[j++] = 0;
			tmp[j++] = 0;
		}
		for (i = gap; i < nw; i++) {
			tmp[j++] = (u8)(words[i] >> 8);
			tmp[j++] = (u8)words[i];
		}
		memcpy(addr, tmp, 16);
		return 0;
	}
	if (nw != 8)
		return -EINVAL;
	for (int i = 0; i < 8; i++) {
		addr[i * 2] = (u8)(words[i] >> 8);
		addr[i * 2 + 1] = (u8)words[i];
	}
	return 0;
}

int net_ipv6_format(const u8 addr[16], char *buf, u32 size)
{
	int i;
	size_t used = 0;

	if (!buf || !size)
		return -EINVAL;
	buf[0] = '\0';
	for (i = 0; i < 8; i++) {
		u32 w = ((u32)addr[i * 2] << 8) | addr[i * 2 + 1];
		int n;

		n = snprintf(buf + used, size > used ? size - used : 0,
			     i ? ":%x" : "%x", (unsigned int)w);
		if (n < 0)
			return -EINVAL;
		used += (size_t)n;
	}
	return 0;
}

int net_ipv6_ping(const u8 addr[16], u32 count)
{
	(void)addr;
	(void)count;
	return 0;
}

void net_ipv6_local(u8 addr[16])
{
	memset(addr, 0, 16);
	addr[0] = 0xfe;
	addr[1] = 0x80;
}

long io_net_cmd(unsigned int op, const char *in, char *out, size_t outlen)
{
	return ironos_net_cmd(op, in, out, outlen);
}

long io_net_connect(unsigned int ip, unsigned int port,
		    unsigned int timeout_ms)
{
	return ironos_net_connect(ip, port, timeout_ms);
}

long io_net_send(long fd, const void *buf, size_t len)
{
	return ironos_net_send(fd, buf, len);
}

long io_net_recv(long fd, void *buf, size_t len, unsigned int timeout_ms)
{
	return ironos_net_recv(fd, buf, len, timeout_ms);
}

long io_net_close(long fd)
{
	return ironos_net_close(fd);
}

long io_net_dns(const char *host, unsigned int *out_ip)
{
	return ironos_net_dns(host, out_ip);
}

long io_net_dns6(const char *host, unsigned char out_ip6[16])
{
	return ironos_net_dns6(host, out_ip6);
}

