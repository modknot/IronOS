/* SPDX-License-Identifier: GPL-2.0 */
/*
 * IPv6 link-local stack: EUI-64 address derivation, ICMPv6 echo
 * responder/requester and neighbour solicitation/advertisement.  Upper
 * layer IPv6 TCP/UDP sockets are not implemented yet.
 */

#include <kernel/net.h>
#include <kernel/printk.h>
#include <kernel/string.h>
#include <kernel/timer.h>
#include <kernel/types.h>

#define IPV6_HDR_LEN 40
#define IPV6_NEXT_ICMPV6 58
#define ICMPV6_ECHO_REQ 128
#define ICMPV6_ECHO_REP 129
#define ICMPV6_NS 135
#define ICMPV6_NA 136

struct ipv6_hdr {
	u8 vtcfl[4];
	u8 payload_len[2];
	u8 next_hdr;
	u8 hop_limit;
	u8 src[16];
	u8 dst[16];
} __attribute__((packed));

static u8 local6[16];
static int local6_ready;

struct neigh6 {
	u8 addr[16];
	u8 mac[ETH_ALEN];
	int valid;
};

static struct neigh6 neigh6_cache[4];
static u16 ping6_id = 0x4952;
static u16 ping6_seq;
static volatile int ping6_replies;

static u16 rd16(const u8 *p)
{
	return (u16)((p[0] << 8) | p[1]);
}

static void wr16(u8 *p, u16 v)
{
	p[0] = (u8)(v >> 8);
	p[1] = (u8)v;
}

void net_ipv6_local(u8 addr[16])
{
	u8 mac[ETH_ALEN];

	if (!local6_ready) {
		net_get_mac(mac);
		memset(local6, 0, 16);
		local6[0] = 0xfe;
		local6[1] = 0x80;
		local6[8] = mac[0] ^ 0x02;
		local6[9] = mac[1];
		local6[10] = mac[2];
		local6[11] = 0xff;
		local6[12] = 0xfe;
		local6[13] = mac[3];
		local6[14] = mac[4];
		local6[15] = mac[5];
		local6_ready = 1;
	}
	memcpy(addr, local6, 16);
}

static u16 csum6(const u8 src[16], const u8 dst[16], u8 next,
		 const void *data, u32 len)
{
	u32 sum = 0;
	u8 pseudo[40];

	memcpy(pseudo, src, 16);
	memcpy(pseudo + 16, dst, 16);
	pseudo[32] = (u8)(len >> 24);
	pseudo[33] = (u8)(len >> 16);
	pseudo[34] = (u8)(len >> 8);
	pseudo[35] = (u8)len;
	pseudo[36] = 0;
	pseudo[37] = 0;
	pseudo[38] = 0;
	pseudo[39] = next;
	sum = net_csum_add(sum, pseudo, 40);
	sum = net_csum_add(sum, data, len);
	return net_csum_fold(sum);
}

static int ipv6_send(const u8 eth_dst[ETH_ALEN], const u8 src[16],
		     const u8 dst[16], u8 next, const void *payload, u32 len)
{
	u8 frame[NET_FRAME_MAX];
	struct eth_hdr *eth = (struct eth_hdr *)frame;
	struct ipv6_hdr *ip6 = (struct ipv6_hdr *)(frame + ETH_HDR_LEN);

	if (IPV6_HDR_LEN + len > NET_MTU)
		return -1;
	memset(frame, 0, ETH_HDR_LEN + IPV6_HDR_LEN);
	memcpy(eth->dst, eth_dst, ETH_ALEN);
	net_get_mac(eth->src);
	eth->type = net_htons(ETH_TYPE_IPV6);
	ip6->vtcfl[0] = 0x60;
	wr16(ip6->payload_len, (u16)len);
	ip6->next_hdr = next;
	ip6->hop_limit = 64;
	memcpy(ip6->src, src, 16);
	memcpy(ip6->dst, dst, 16);
	memcpy(frame + ETH_HDR_LEN + IPV6_HDR_LEN, payload, len);
	return net_send_frame(frame, ETH_HDR_LEN + IPV6_HDR_LEN + len);
}

static void make_solicited(const u8 target[16], u8 mcast[16], u8 eth[6])
{
	memset(mcast, 0, 16);
	mcast[0] = 0xff;
	mcast[1] = 0x02;
	mcast[11] = 0x01;
	mcast[12] = 0xff;
	mcast[13] = target[13];
	mcast[14] = target[14];
	mcast[15] = target[15];
	eth[0] = 0x33;
	eth[1] = 0x33;
	eth[2] = 0xff;
	eth[3] = target[13];
	eth[4] = target[14];
	eth[5] = target[15];
}

static void neigh6_learn(const u8 addr[16], const u8 mac[6])
{
	int slot = 0;

	for (int i = 0; i < 4; i++) {
		if (neigh6_cache[i].valid &&
		    !memcmp(neigh6_cache[i].addr, addr, 16)) {
			memcpy(neigh6_cache[i].mac, mac, 6);
			return;
		}
		if (!neigh6_cache[i].valid) {
			slot = i;
			break;
		}
	}
	memcpy(neigh6_cache[slot].addr, addr, 16);
	memcpy(neigh6_cache[slot].mac, mac, 6);
	neigh6_cache[slot].valid = 1;
}

static int neigh6_lookup(const u8 addr[16], u8 mac[6])
{
	for (int i = 0; i < 4; i++) {
		if (neigh6_cache[i].valid &&
		    !memcmp(neigh6_cache[i].addr, addr, 16)) {
			memcpy(mac, neigh6_cache[i].mac, 6);
			return 0;
		}
	}
	return -1;
}

static void send_ns(const u8 target[16], const u8 src[16])
{
	u8 mcast[16], eth[6];
	u8 icmp[8 + 16 + 8];
	u8 mac[6];

	make_solicited(target, mcast, eth);
	memset(icmp, 0, sizeof(icmp));
	icmp[0] = ICMPV6_NS;
	memcpy(icmp + 8, target, 16);
	icmp[24] = 1;
	icmp[25] = 1;
	net_get_mac(mac);
	memcpy(icmp + 26, mac, 6);
	wr16(icmp + 2, csum6(src, mcast, IPV6_NEXT_ICMPV6, icmp, sizeof(icmp)));
	ipv6_send(eth, src, mcast, IPV6_NEXT_ICMPV6, icmp, sizeof(icmp));
}

static int ipv6_resolve(const u8 target[16], u8 mac[6], u32 timeout_ms)
{
	u8 src[16];
	u64 deadline;

	if (neigh6_lookup(target, mac) == 0)
		return 0;
	net_ipv6_local(src);
	send_ns(target, src);
	deadline = get_jiffies() + timeout_ms;
	while (get_jiffies() < deadline) {
		net_poll();
		if (neigh6_lookup(target, mac) == 0)
			return 0;
	}
	return -1;
}

static void icmp6_input(const u8 src[16], const u8 dst[16], const u8 *data,
			u32 len, const u8 smac[6])
{
	u8 type;

	if (len < 8)
		return;
	if (csum6(src, dst, IPV6_NEXT_ICMPV6, data, len) != 0)
		return;
	type = data[0];
	if (type == ICMPV6_ECHO_REQ) {
		u8 reply[NET_MTU - IPV6_HDR_LEN];
		u8 my[16], mac[6];
		u8 dmac[6];

		if (len > sizeof(reply))
			return;
		net_ipv6_local(my);
		if (memcmp(dst, my, 16) != 0)
			return;
		memcpy(reply, data, len);
		reply[0] = ICMPV6_ECHO_REP;
		reply[2] = reply[3] = 0;
		wr16(reply + 2, csum6(my, src, IPV6_NEXT_ICMPV6, reply, len));
		net_get_mac(mac);
		if (memcmp(src, my, 16) == 0)
			memcpy(dmac, mac, 6);
		else if (neigh6_lookup(src, dmac) < 0)
			return;
		ipv6_send(dmac, my, src, IPV6_NEXT_ICMPV6, reply, len);
	} else if (type == ICMPV6_NS) {
		u8 my[16], target[16], mcast[16], eth[6];
		u8 icmp[8 + 16 + 8];
		u8 mac[6];

		if (len < 24)
			return;
		net_ipv6_local(my);
		memcpy(target, data + 8, 16);
		if (memcmp(target, my, 16) != 0)
			return;
		if (len >= 32 && data[24] == 1 && data[25] == 1)
			neigh6_learn(src, data + 26);
		else if (smac)
			neigh6_learn(src, smac);
		make_solicited(my, mcast, eth);
		memset(icmp, 0, sizeof(icmp));
		icmp[0] = ICMPV6_NA;
		icmp[4] = 0x60;
		memcpy(icmp + 8, my, 16);
		icmp[24] = 2;
		icmp[25] = 1;
		net_get_mac(mac);
		memcpy(icmp + 26, mac, 6);
		wr16(icmp + 2, csum6(my, src, IPV6_NEXT_ICMPV6, icmp, sizeof(icmp)));
		if (neigh6_lookup(src, eth) < 0)
			memcpy(eth, smac, ETH_ALEN);
		ipv6_send(eth, my, src, IPV6_NEXT_ICMPV6, icmp, sizeof(icmp));
	} else if (type == ICMPV6_NA) {
		u8 target[16];

		if (len < 24)
			return;
		memcpy(target, data + 8, 16);
		if (len >= 32 && data[24] == 2 && data[25] == 1)
			neigh6_learn(target, data + 26);
		else if (smac)
			neigh6_learn(target, smac);
	} else if (type == ICMPV6_ECHO_REP) {
		if (len >= 8 && rd16(data + 4) == ping6_id &&
		    memcmp(dst, local6, 16) == 0)
			ping6_replies++;
	}
}

void ipv6_input(const u8 *frame, u32 len)
{
	const struct eth_hdr *eth = (const struct eth_hdr *)frame;
	const struct ipv6_hdr *ip6;
	u32 pay;

	if (len < ETH_HDR_LEN + IPV6_HDR_LEN)
		return;
	ip6 = (const struct ipv6_hdr *)(frame + ETH_HDR_LEN);
	if ((ip6->vtcfl[0] >> 4) != 6)
		return;
	pay = rd16(ip6->payload_len);
	if (pay > len - ETH_HDR_LEN - IPV6_HDR_LEN)
		return;
	if (ip6->next_hdr == IPV6_NEXT_ICMPV6)
		icmp6_input(ip6->src, ip6->dst,
			    frame + ETH_HDR_LEN + IPV6_HDR_LEN, pay, eth->src);
}

int net_ipv6_ping(const u8 addr[16], u32 count)
{
	u8 src[16], mac[6];
	int replies = 0;
	u16 seq;

	net_ipv6_local(src);
	if (ipv6_resolve(addr, mac, 2000) < 0)
		return 0;
	for (u32 i = 0; i < count; i++) {
		u8 icmp[8 + 32];
		int before;
		u64 deadline;

		memset(icmp, 0, sizeof(icmp));
		icmp[0] = ICMPV6_ECHO_REQ;
		wr16(icmp + 4, ping6_id);
		seq = ++ping6_seq;
		wr16(icmp + 6, seq);
		memcpy(icmp + 8, "IronOS-IPv6-probe", 17);
		wr16(icmp + 2, csum6(src, addr, IPV6_NEXT_ICMPV6, icmp, sizeof(icmp)));
		before = ping6_replies;
		if (ipv6_send(mac, src, addr, IPV6_NEXT_ICMPV6, icmp,
			      sizeof(icmp)) < 0)
			continue;
		deadline = get_jiffies() + 1000;
		while (get_jiffies() < deadline && ping6_replies == before) {
			net_poll();
			ipv6_resolve(addr, mac, 10);
		}
		if (ping6_replies > before)
			replies++;
	}
	return replies;
}

int net_ipv6_format(const u8 addr[16], char *buf, u32 size)
{
	static const char hex[] = "0123456789abcdef";
	int n = 0;

	for (int i = 0; i < 8; i++) {
		for (int s = 12; s >= 0; s -= 4) {
			if (n + 1 < (int)size)
				buf[n++] = hex[(addr[i * 2 + (s < 8 ? 0 : 1)] >>
						 (s < 8 ? s : s - 8)) & 0xf];
		}
		if (i < 7 && n + 1 < (int)size)
			buf[n++] = ':';
	}
	buf[n] = 0;
	return n;
}

int net_ipv6_parse(const char *text, u8 addr[16])
{
	u8 out[16];
	int head[8], tail[8];
	int nh = 0, nt = 0;
	int gap = 0;
	const char *p = text;

	memset(out, 0, 16);
	if (!p || !*p)
		return -1;
	if (p[0] == ':' && p[1] == ':') {
		gap = 1;
		p += 2;
		if (!*p) {
			memcpy(addr, out, 16);
			return 0;
		}
	}
	while (*p) {
		u32 v = 0;
		int digits = 0;

		while (*p && *p != ':') {
			char c = *p++;
			u32 d;
			if (c >= '0' && c <= '9')
				d = (u32)(c - '0');
			else if (c >= 'a' && c <= 'f')
				d = (u32)(c - 'a' + 10);
			else if (c >= 'A' && c <= 'F')
				d = (u32)(c - 'A' + 10);
			else
				return -1;
			v = (v << 4) | d;
			if (++digits > 4)
				return -1;
		}
		if (!digits || v > 0xffff)
			return -1;
		if (!gap) {
			if (nh >= 8)
				return -1;
			head[nh++] = (int)v;
		} else {
			if (nt >= 8)
				return -1;
			tail[nt++] = (int)v;
		}
		if (!*p)
			break;
		p++;
		if (*p == ':') {
			if (gap)
				return -1;
			gap = 1;
			p++;
			if (!*p)
				break;
		}
	}
	if (!gap && nh + nt != 8)
		return -1;
	if (nh + nt > 7)
		return -1;
	for (int i = 0; i < nh; i++)
		out[i * 2] = (u8)(head[i] >> 8), out[i * 2 + 1] = (u8)head[i];
	for (int i = 0; i < nt; i++) {
		int idx = 8 - nt + i;
		out[idx * 2] = (u8)(tail[i] >> 8);
		out[idx * 2 + 1] = (u8)tail[i];
	}
	memcpy(addr, out, 16);
	return 0;
}

void net_print_ipv6_info(void)
{
	u8 addr[16];
	char text[64];

	net_ipv6_local(addr);
	net_ipv6_format(addr, text, sizeof(text));
	printk("ipv6: %s/64 (eui64, link-local)\n", text);
}