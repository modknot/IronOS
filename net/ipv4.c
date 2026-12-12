/* SPDX-License-Identifier: GPL-2.0 */
/*
 * IPv4 input/output.  Outgoing datagrams are split on the 8-byte fragment
 * boundary; incoming fragments go through ipv4-frag.c.  Checksums fold in
 * native 16-bit words; on little-endian x86 the stored value already carries
 * the byte order the wire expects.
 */

#include <kernel/net.h>
#include <kernel/printk.h>
#include <kernel/string.h>
#include <kernel/timer.h>
#include <kernel/types.h>

#include "ipv4-priv.h"

#define ICMP_ECHO_REPLY		0
#define ICMP_ECHO_REQUEST	8

static u16 ip_ident;
static u16 ping_ident = 0x4952;
static volatile int ping_reply;
static volatile u64 ping_rtt;
static volatile u16 ping_wait_seq;

u32 net_csum_add(u32 sum, const void *data, u32 len)
{
	const u8 *p = data;

	while (len > 1) {
		sum += (u32)p[0] | ((u32)p[1] << 8);
		p += 2;
		len -= 2;
	}

	if (len)
		sum += p[0];

	return sum;
}

u16 net_csum_fold(u32 sum)
{
	while (sum >> 16)
		sum = (sum & 0xffff) + (sum >> 16);

	return (u16)~sum;
}

u16 net_csum_pseudo(u32 src, u32 dst, u8 proto, const void *data, u32 len)
{
	u8 pseudo[12];
	u32 sum = 0;

	memcpy(pseudo, &src, 4);
	memcpy(pseudo + 4, &dst, 4);
	pseudo[8] = 0;
	pseudo[9] = proto;
	pseudo[10] = (u8)(net_htons((u16)len) & 0xff);
	pseudo[11] = (u8)(net_htons((u16)len) >> 8);

	sum = net_csum_add(sum, pseudo, sizeof(pseudo));
	sum = net_csum_add(sum, data, len);

	return net_csum_fold(sum);
}

static int route_mac(u32 dst, u8 mac[ETH_ALEN])
{
	u32 nexthop;

	if (net_route_lookup(dst, &nexthop) < 0)
		return -1;

	return net_arp_resolve(nexthop, mac, 1000);
}

static int ip_emit(u32 dst, u8 proto, u16 id, u16 frag, const void *payload,
		   u32 len, const u8 *mac)
{
	u8 frame[NET_FRAME_MAX];
	struct eth_hdr *eth = (struct eth_hdr *)frame;
	struct ip_hdr *ip = (struct ip_hdr *)(frame + ETH_HDR_LEN);

	if (len > NET_MTU - 20)
		return -1;

	net_get_mac(eth->src);
	memcpy(eth->dst, mac, ETH_ALEN);
	eth->type = net_htons(ETH_TYPE_IP);

	memset(ip, 0, sizeof(*ip));
	ip->version_ihl = 0x45;
	ip->tos = 0;
	ip->total_len = net_htons((u16)(20 + len));
	ip->id = net_htons(id);
	ip->frag = net_htons(frag);
	ip->ttl = 64;
	ip->proto = proto;
	ip->src = net_local_ip();
	ip->dst = dst;

	if (len)
		memcpy(frame + ETH_HDR_LEN + 20, payload, len);

	ip->checksum = net_csum_fold(net_csum_add(0, ip, 20));
	return net_send_frame(frame, ETH_HDR_LEN + 20 + len);
}

int ip_send(u32 dst, u8 proto, const void *payload, u32 len)
{
	u8 mac[ETH_ALEN];
	u16 id;
	u32 off;

	if (!net_ready() || !net_local_ip() || (!payload && len) ||
	    len > IP_REASS_MAX)
		return -1;
	if (route_mac(dst, mac) < 0)
		return -1;

	id = ++ip_ident;

	if (len <= NET_MTU - 20)
		return ip_emit(dst, proto, id, 0, payload, len, mac);

	off = 0;
	while (off < len) {
		u32 chunk = len - off;
		u16 frag;
		int more;

		if (chunk > ((NET_MTU - 20) & ~7u))
			chunk = (NET_MTU - 20) & ~7u;
		more = off + chunk < len;
		frag = (u16)((off / 8) | (more ? 0x2000 : 0));
		if (ip_emit(dst, proto, id, frag, (const u8 *)payload + off,
			    chunk, mac) < 0)
			return -1;
		off += chunk;
	}

	return 0;
}

static void icmp_input(const u8 *pkt, u32 len, u32 src)
{
	const struct icmp_hdr *icmp = (const struct icmp_hdr *)pkt;
	u8 reply[NET_MTU];
	struct icmp_hdr *r;

	if (len < sizeof(*icmp))
		return;

	if (net_csum_fold(net_csum_add(0, pkt, len)) != 0)
		return;

	if (icmp->type == ICMP_ECHO_REQUEST) {
		if (len > sizeof(reply))
			return;
		memcpy(reply, pkt, len);
		r = (struct icmp_hdr *)reply;
		r->type = ICMP_ECHO_REPLY;
		r->code = 0;
		r->checksum = 0;
		r->checksum = net_csum_fold(net_csum_add(0, reply, len));
		(void)ip_send(src, IP_PROTO_ICMP, reply, len);
		return;
	}

	if (icmp->type == ICMP_ECHO_REPLY &&
	    icmp->id == ping_ident && icmp->seq == ping_wait_seq) {
		ping_rtt = get_jiffies();
		ping_reply = 1;
	}
}

void ip_deliver(u32 src, u32 dst, u8 proto, const u8 *payload, u32 len)
{
	(void)dst;

	switch (proto) {
	case IP_PROTO_ICMP:
		icmp_input(payload, len, src);
		break;
	case IP_PROTO_UDP:
		udp_input(payload, len, src, dst);
		break;
	case IP_PROTO_TCP:
		tcp_input(payload, len, src, dst);
		break;
	default:
		break;
	}
}

void ip_input(const u8 *frame, u32 len)
{
	const struct ip_hdr *ip = (const struct ip_hdr *)(frame + ETH_HDR_LEN);
	u32 total;
	u32 hdr_len;
	u32 payload_len;
	u16 frag;
	const u8 *payload;

	if (len < ETH_HDR_LEN + sizeof(struct ip_hdr))
		return;

	printk("ip: input len=%u vihl=%x total=%u proto=%u\n",
	       (unsigned int)len, (unsigned int)ip->version_ihl,
	       (unsigned int)net_ntohs(ip->total_len), (unsigned int)ip->proto);

	if ((ip->version_ihl & 0xf0) != 0x40)
		return;
	if (ip->ttl == 0 || ip->src == 0 ||
	    (ip->src & 0xf0u) == 0xe0u)
		return;

	total = net_ntohs(ip->total_len);
	if (total < 20 || ETH_HDR_LEN + total > len)
		return;

	hdr_len = (u32)(ip->version_ihl & 0x0f) * 4;
	if (hdr_len < 20 || hdr_len > total)
		return;

	if (net_csum_fold(net_csum_add(0, ip, hdr_len)) != 0)
		return;

	if (ip->dst != net_local_ip() &&
	    ip->dst != 0xffffffffUL &&
	    ip->dst != (net_local_ip() | ~net_netmask()))
		return;

	frag = net_ntohs(ip->frag);
	if (frag & 0x8000)
		return;
	payload = frame + ETH_HDR_LEN + hdr_len;
	payload_len = total - hdr_len;

	if ((frag & 0x3fff) != 0) {
		ip_frag_input(ip->src, ip->dst, ip->proto, net_ntohs(ip->id),
			      frag, payload, payload_len);
		return;
	}

	ip_deliver(ip->src, ip->dst, ip->proto, payload, payload_len);
}

int net_ping_ex(u32 ip, u32 count, u32 payload_len)
{
	u8 mac[ETH_ALEN];
	u8 pkt[8 + 2048];
	struct icmp_hdr *icmp = (struct icmp_hdr *)pkt;
	u32 pkt_len;
	int i;
	int replies = 0;
	char ipbuf[24];

	if (!count || count > 100)
		return -1;
	if (payload_len > 2048)
		payload_len = 2048;
	pkt_len = 8 + payload_len;

	net_format_ip(ip, ipbuf, sizeof(ipbuf));

	if (route_mac(ip, mac) < 0) {
		printk("ping: no ARP reply from %s\n", ipbuf);
		return -1;
	}

	for (i = 0; i < (int)count; i++) {
		u64 sent;
		u64 deadline;
		int got = 0;

		memset(pkt, 0, pkt_len);
		icmp->type = ICMP_ECHO_REQUEST;
		icmp->code = 0;
		icmp->id = ping_ident;
		icmp->seq = (u16)i;
		icmp->checksum = 0;
		icmp->checksum = net_csum_fold(net_csum_add(0, pkt, pkt_len));

		ping_wait_seq = (u16)i;
		ping_reply = 0;
		sent = get_jiffies();

		if (ip_send(ip, IP_PROTO_ICMP, pkt, pkt_len) < 0) {
			printk("ping: send failed\n");
			break;
		}

		deadline = sent + 2000;
		while (get_jiffies() < deadline) {
			net_poll();
			if (ping_reply) {
				got = 1;
				break;
			}
		}

		if (got) {
			printk("ping: %u bytes seq=%d time=%llu ms\n",
			       (unsigned int)pkt_len, i,
			       (unsigned long long)(ping_rtt - sent));
			replies++;
		} else {
			printk("ping: seq=%d timeout\n", i);
		}

		deadline = get_jiffies() + 100;
		while (get_jiffies() < deadline)
			net_poll();
	}

	printk("--- %s ping statistics ---\n", ipbuf);
	printk("%d transmitted, %d received\n", (int)count, replies);

	return replies;
}

int net_ping(u32 ip, u32 count)
{
	return net_ping_ex(ip, count, 32);
}
