/* SPDX-License-Identifier: GPL-2.0 */
#include <kernel/net.h>
#include <kernel/printk.h>
#include <kernel/string.h>
#include <kernel/types.h>

#include "firewall.h"

#define IPV6_NEXT_HOPOPTS 0
#define IPV6_NEXT_ROUTING 43
#define IPV6_NEXT_FRAGMENT 44
#define IPV6_NEXT_AH 51
#define IPV6_NEXT_NONE 59
#define IPV6_NEXT_DSTOPTS 60

static u16 rd16(const u8 *p)
{
	return (u16)((u16)p[0] << 8 | p[1]);
}

void net_fw_format_addr(u8 family, const u8 addr[16], u8 prefix, char *buf,
			size_t size)
{
	char ip[48];

	if (!buf || !size)
		return;
	if (!family) {
		snprintf(buf, size, "any");
		return;
	}
	if (family == 4) {
		u32 v4;

		memcpy(&v4, addr, 4);
		net_format_ip(v4, ip, sizeof(ip));
		snprintf(buf, size, "%s/%u", ip, (unsigned int)prefix);
		return;
	}
	net_ipv6_format(addr, ip, sizeof(ip));
	snprintf(buf, size, "%s/%u", ip, (unsigned int)prefix);
}

static int parse_l4(struct net_fw_packet *pkt, const u8 *l4, u32 l4len)
{
	u8 proto = pkt->proto;

	pkt->has_l4 = 1;
	if (proto == IP_PROTO_TCP) {
		u32 hlen;

		if (l4len < 20)
			return -1;
		hlen = (u32)(l4[12] >> 4) * 4;
		if (hlen < 20 || hlen > l4len)
			return -1;
		pkt->sport = rd16(l4);
		pkt->dport = rd16(l4 + 2);
		pkt->tcp_seq = ((u32)rd16(l4 + 4) << 16) | rd16(l4 + 6);
		pkt->tcp_ack = ((u32)rd16(l4 + 8) << 16) | rd16(l4 + 10);
		pkt->tcp_flags = l4[13];
		pkt->payload_len = (u16)(l4len - hlen);
		pkt->has_ports = 1;
		return 0;
	}
	if (proto == IP_PROTO_UDP) {
		if (l4len < 8)
			return -1;
		pkt->sport = rd16(l4);
		pkt->dport = rd16(l4 + 2);
		pkt->has_ports = 1;
		return 0;
	}
	if (proto == IP_PROTO_ICMP || proto == NET_FW_PROTO_ICMPV6) {
		if (l4len < 4)
			return -1;
		pkt->icmp_type = l4[0];
		if ((proto == IP_PROTO_ICMP &&
		     (pkt->icmp_type == 0 || pkt->icmp_type == 8)) ||
		    (proto == NET_FW_PROTO_ICMPV6 &&
		     (pkt->icmp_type == 128 || pkt->icmp_type == 129))) {
			if (l4len < 8)
				return -1;
			pkt->sport = rd16(l4 + 4);
			pkt->dport = pkt->sport;
			pkt->has_ports = 1;
		}
		return 0;
	}
	return 0;
}

static int parse_ipv4(const u8 *frame, u32 len, struct net_fw_packet *pkt)
{
	const u8 *ip = frame + ETH_HDR_LEN;
	u32 avail = len - ETH_HDR_LEN;
	u32 ihl, total;
	u16 frag;

	if (avail < 20 || (ip[0] >> 4) != 4)
		return -1;
	ihl = (u32)(ip[0] & 0x0f) * 4;
	total = rd16(ip + 2);
	if (ihl < 20 || ihl > avail || total < ihl || total > avail)
		return -1;
	pkt->family = 4;
	pkt->proto = ip[9];
	memcpy(pkt->src, ip + 12, 4);
	memcpy(pkt->dst, ip + 16, 4);
	frag = rd16(ip + 6);
	if ((frag & 0x1fff) != 0)
		return 1;
	return parse_l4(pkt, ip + ihl, total - ihl) < 0 ? -1 : 1;
}

static int parse_ipv6(const u8 *frame, u32 len, struct net_fw_packet *pkt)
{
	const u8 *ip = frame + ETH_HDR_LEN;
	u32 avail = len - ETH_HDR_LEN;
	u32 payload, off = 40, remain;
	u8 next;

	if (avail < 40 || (ip[0] >> 4) != 6)
		return -1;
	payload = rd16(ip + 4);
	if (payload > avail - 40)
		return -1;
	if (!payload)
		payload = avail - 40;
	pkt->family = 6;
	memcpy(pkt->src, ip + 8, 16);
	memcpy(pkt->dst, ip + 24, 16);
	next = ip[6];
	remain = payload;
	for (;;) {
		u32 hlen;
		u16 frag;

		if (next == IPV6_NEXT_HOPOPTS || next == IPV6_NEXT_ROUTING ||
		    next == IPV6_NEXT_DSTOPTS) {
			if (remain < 8)
				return -1;
			hlen = ((u32)ip[off + 1] + 1) * 8;
			if (hlen > remain)
				return -1;
			next = ip[off];
			off += hlen;
			remain -= hlen;
			continue;
		}
		if (next == IPV6_NEXT_AH) {
			if (remain < 8)
				return -1;
			hlen = ((u32)ip[off + 1] + 2) * 4;
			if (hlen > remain)
				return -1;
			next = ip[off];
			off += hlen;
			remain -= hlen;
			continue;
		}
		if (next == IPV6_NEXT_FRAGMENT) {
			if (remain < 8)
				return -1;
			frag = rd16(ip + off + 2);
			next = ip[off];
			off += 8;
			remain -= 8;
			if ((frag & 0xfff8) != 0)
				return 1;
			continue;
		}
		break;
	}
	pkt->proto = next;
	if (next == IPV6_NEXT_NONE)
		return 1;
	return parse_l4(pkt, ip + off, remain) < 0 ? -1 : 1;
}

int net_fw_parse_frame(const void *frame, u32 len, int outbound,
		       struct net_fw_packet *pkt)
{
	const u8 *p = frame;
	u16 type;

	(void)outbound;
	memset(pkt, 0, sizeof(*pkt));
	if (!p || len < ETH_HDR_LEN)
		return -1;
	type = rd16(p + 12);
	if (type != ETH_TYPE_IP && type != ETH_TYPE_IPV6)
		return 0;
	pkt->bytes = len;
	if (type == ETH_TYPE_IP)
		return parse_ipv4(p, len, pkt);
	return parse_ipv6(p, len, pkt);
}
