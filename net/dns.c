/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Minimal A/IN resolver.  Compression pointers are bounded to the response
 * and followed with a jump counter; CNAME records are skipped while later
 * answer records are scanned for the address.
 */

#include <kernel/net.h>
#include <kernel/printk.h>
#include <kernel/string.h>
#include <kernel/types.h>

#define DNS_PORT	53
#define DNS_RX_MAX	512
#define DNS_MAX_JUMPS	16

struct dns_hdr {
	u16 id;
	u16 flags;
	u16 qdcount;
	u16 ancount;
	u16 nscount;
	u16 arcount;
} __attribute__((packed));

static u16 dns_id = 0x6a01;

static u16 dns_u16(const u8 *p)
{
	return (u16)((u16)p[0] << 8 | p[1]);
}

static int dns_encode_name(u8 *out, u32 max, const char *name)
{
	u32 n = 0;

	while (*name) {
		const char *dot = name;
		u32 label = 0;

		while (*dot && *dot != '.') {
			dot++;
			label++;
		}

		if (label == 0 || label > 63 || n + 1 + label + 1 > max)
			return -1;

		out[n++] = (u8)label;
		memcpy(out + n, name, label);
		n += label;

		name = dot;
		if (*name == '.')
			name++;
	}

	if (n + 1 > max)
		return -1;

	out[n++] = 0;

	return (int)n;
}

/*
 * Return the byte after a possibly-compressed name field.  base is the
 * first byte of the DNS response so a compression offset cannot escape
 * the packet.
 */
static const u8 *dns_skip_name(const u8 *p, const u8 *base, const u8 *end)
{
	int jumps = 0;
	const u8 *next = NULL;

	while (p < end) {
		u8 b = *p;

		if (b == 0)
			return next ? next : p + 1;

		if ((b & 0xc0) == 0xc0) {
			u16 off;
			const u8 *target;

			if (p + 1 >= end || ++jumps > DNS_MAX_JUMPS)
				return NULL;
			off = (u16)(((b & 0x3f) << 8) | p[1]);
			if (off < 12)
				return NULL;
			target = base + off;
			if (target >= end)
				return NULL;
			/* The next field follows the pointer in the original name. */
			if (!next)
				next = p + 2;
			p = target;
			continue;
		}

		if (b > 63 || p + 1 + b > end)
			return NULL;
		p += 1 + b;
	}

	return NULL;
}

int net_dns_lookup(const char *name, u32 *out_ip, u32 timeout_ms)
{
	u8 query[DNS_RX_MAX];
	u8 reply[DNS_RX_MAX];
	struct dns_hdr *qh = (struct dns_hdr *)query;
	const struct dns_hdr *rh = (const struct dns_hdr *)reply;
	int nlen;
	int rlen;
	const u8 *p;
	const u8 *end;
	u16 qd;
	u16 an;
	u16 flags;
	int i;
	u32 src_ip;
	u16 src_port;
	u16 id;
	u16 sport;
	u32 wait_ms;
	int attempt;
	char encoded[128];

	if (!name || !out_ip || !*name)
		return -1;

	nlen = dns_encode_name((u8 *)encoded, sizeof(encoded), name);
	if (nlen < 0 || (u32)nlen + 16 > sizeof(query))
		return -1;

	memset(query, 0, sizeof(query));
	id = dns_id++;
	qh->id = net_htons(id);
	qh->flags = net_htons(0x0100);	/* recursion desired */
	qh->qdcount = net_htons(1);

	memcpy(query + 12, encoded, (u32)nlen);

	p = query + 12 + nlen;
	((u8 *)p)[0] = 0; ((u8 *)p)[1] = 1;	/* type A, network order */
	((u8 *)p)[2] = 0; ((u8 *)p)[3] = 1;	/* class IN */
	rlen = 12 + nlen + 4;

	sport = (u16)(0xc000 + (id & 0xff));
	if (net_udp_bind(sport) < 0)
		return -1;

	wait_ms = timeout_ms / 3;
	if (!wait_ms)
		wait_ms = 1;

	rlen = -1;
	for (attempt = 0; attempt < 3; attempt++) {
		net_udp_flush();
		if (net_udp_send(net_dns_ip(), DNS_PORT, sport, query,
				 (u32)(12 + nlen + 4)) < 0)
			break;
		rlen = net_udp_recv_on(sport, &src_ip, &src_port, reply,
				       sizeof(reply), wait_ms);
		if (rlen >= 12)
			break;
	}

	net_udp_unbind(sport);

	if (rlen < 12)
		return -1;

	if (src_ip != net_dns_ip() || src_port != DNS_PORT) {
		printk("dns: source mismatch\n");
		return -1;
	}

	if (rh->id != net_htons(id)) {
		printk("dns: id mismatch\n");
		return -1;
	}

	flags = net_ntohs(rh->flags);
	if (!(flags & 0x8000) || (flags & 0x7800) != 0 ||
	    (flags & 0x000f) != 0) {
		printk("dns: flags invalid\n");
		return -1;
	}

	qd = net_ntohs(rh->qdcount);
	an = net_ntohs(rh->ancount);

	p = reply + 12;
	end = reply + rlen;

	for (i = 0; i < (int)qd; i++) {
		p = dns_skip_name(p, reply, end);
		if (!p) {
			printk("dns: qname bad\n");
			return -1;
		}
		if (p + 4 > end) {
			printk("dns: question short\n");
			return -1;
		}
		if (dns_u16(p) != 1 || dns_u16(p + 2) != 1) {
			printk("dns: question type invalid\n");
			return -1;
		}
		p += 4;
	}

	for (i = 0; i < (int)an; i++) {
		u16 type;
		u16 class;
		u16 rdlen;
		const u8 *rdata;

		p = dns_skip_name(p, reply, end);
		if (!p) {
			printk("dns: answer name bad\n");
			return -1;
		}
		if (p + 10 > end) {
			printk("dns: answer short\n");
			return -1;
		}

		type = dns_u16(p);
		class = dns_u16(p + 2);
		rdlen = dns_u16(p + 8);
		rdata = p + 10;

		if (rdata + rdlen > end) {
			printk("dns: rdata overrun\n");
			return -1;
		}

		if (type == 1 && class == 1 && rdlen == 4) {
			*out_ip = net_ip4(rdata[0], rdata[1], rdata[2],
					  rdata[3]);
			return 0;
		}

		/* CNAME is skipped; a following A record is the answer. */
		p = rdata + rdlen;
	}

	return -1;
}
