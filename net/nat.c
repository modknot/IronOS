/* SPDX-License-Identifier: GPL-2.0 */
/*
 * IPv4 NAT: destination port forwarding and source masquerading for
 * forwarded LAN traffic.  Only TCP and UDP ports are translated; ICMP
 * echo forwarding is not tracked.
 */
#include <kernel/net.h>
#include <kernel/net_nat.h>
#include <kernel/printk.h>
#include <kernel/string.h>
#include <kernel/timer.h>

struct nat_conn {
	u8 used;
	u8 proto;
	u8 kind;		/* 0 forward DNAT, 1 source masquerade */
	u16 orig_sport;
	u16 orig_dport;
	u16 trans_sport;
	u16 trans_dport;
	u32 orig_src;
	u32 orig_dst;
	u32 trans_src;
	u32 trans_dst;
	u64 last_ms;
	u64 packets;
};

static struct net_nat_forward forwards[NET_NAT_MAX_FORWARDS];
static int forward_count;
static struct nat_conn conns[NET_NAT_MAX_CONNS];
static u16 next_ephemeral = 49152;

void net_nat_init(void)
{
	memset(forwards, 0, sizeof(forwards));
	forward_count = 0;
	memset(conns, 0, sizeof(conns));
}

int net_nat_count(void)
{
	return forward_count;
}

int net_nat_enabled(void)
{
	int i;

	if (forward_count)
		return 1;
	for (i = 0; i < NET_NAT_MAX_CONNS; i++) {
		if (conns[i].used)
			return 1;
	}
	return 0;
}

int net_nat_add(u8 proto, u16 ext_port, u32 internal_ip, u16 internal_port)
{
	int i;
	int slot = -1;

	if ((proto != IP_PROTO_TCP && proto != IP_PROTO_UDP) || !ext_port ||
	    !internal_ip || !internal_port)
		return -1;
	for (i = 0; i < forward_count; i++) {
		if (forwards[i].proto == proto &&
		    forwards[i].ext_port == ext_port) {
			slot = i;
			goto store;
		}
	}
	if (forward_count >= NET_NAT_MAX_FORWARDS)
		return -1;
	slot = forward_count++;
store:
	memset(&forwards[slot], 0, sizeof(forwards[slot]));
	forwards[slot].proto = proto;
	forwards[slot].ext_port = ext_port;
	forwards[slot].internal_ip = internal_ip;
	forwards[slot].internal_port = internal_port;
	return 0;
}

int net_nat_delete(int index)
{
	int i;

	if (index < 0 || index >= forward_count)
		return -1;
	for (i = index; i + 1 < forward_count; i++)
		forwards[i] = forwards[i + 1];
	forward_count--;
	if (forward_count >= 0)
		memset(&forwards[forward_count], 0, sizeof(forwards[0]));
	return 0;
}

void net_nat_clear(void)
{
	memset(forwards, 0, sizeof(forwards));
	forward_count = 0;
	memset(conns, 0, sizeof(conns));
}

int net_nat_export(struct net_nat_forward *out, int max)
{
	int n = forward_count < max ? forward_count : max;

	if (out && n > 0)
		memcpy(out, forwards, (size_t)n * sizeof(forwards[0]));
	return n;
}

int net_nat_import(const struct net_nat_forward *in, int count)
{
	int i;

	if (!in || count < 0 || count > NET_NAT_MAX_FORWARDS)
		return -1;
	net_nat_clear();
	for (i = 0; i < count; i++) {
		if ((in[i].proto != IP_PROTO_TCP &&
		     in[i].proto != IP_PROTO_UDP) || !in[i].ext_port ||
		    !in[i].internal_ip || !in[i].internal_port)
			return -1;
		forwards[i] = in[i];
	}
	forward_count = count;
	return 0;
}

int net_nat_format(char *out, size_t outlen)
{
	int i;
	int n = 0;

	if (!out || !outlen)
		return 0;
	out[0] = '\0';
	for (i = 0; i < forward_count; i++) {
		char ip[24];
		int w;

		net_format_ip(forwards[i].internal_ip, ip, sizeof(ip));
		w = snprintf(out + n, n < (int)outlen ? outlen - (size_t)n : 0,
			     "nat #%d %s %u -> %s:%u packets=%llu\n",
			     i + 1,
			     forwards[i].proto == IP_PROTO_TCP ? "tcp" : "udp",
			     (unsigned int)forwards[i].ext_port, ip,
			     (unsigned int)forwards[i].internal_port,
			     (unsigned long long)forwards[i].packets);
		if (w < 0 || (size_t)(n + w) >= outlen)
			break;
		n += w;
	}
	if (!forward_count)
		snprintf(out, outlen, "nat: no port forwarding rules\n");
	return n;
}

static struct nat_conn *conn_find_forward(u8 proto, u32 client, u16 cport,
					  u32 internal, u16 iport)
{
	int i;

	for (i = 0; i < NET_NAT_MAX_CONNS; i++) {
		struct nat_conn *c = &conns[i];

		if (!c->used || c->kind != 0 || c->proto != proto)
			continue;
		if (c->orig_src == client && c->orig_sport == cport &&
		    c->orig_dst == internal && c->orig_dport == iport)
			return c;
	}
	return 0;
}

static struct nat_conn *conn_alloc(u8 proto, u8 kind)
{
	int i;
	int oldest = 0;
	u64 now = get_jiffies();
	u64 oldest_time = ~0ULL;

	for (i = 0; i < NET_NAT_MAX_CONNS; i++) {
		if (!conns[i].used) {
			memset(&conns[i], 0, sizeof(conns[i]));
			conns[i].used = 1;
			conns[i].proto = proto;
			conns[i].kind = kind;
			conns[i].last_ms = now;
			return &conns[i];
		}
		if (conns[i].last_ms < oldest_time) {
			oldest_time = conns[i].last_ms;
			oldest = i;
		}
	}
	memset(&conns[oldest], 0, sizeof(conns[oldest]));
	conns[oldest].used = 1;
	conns[oldest].proto = proto;
	conns[oldest].kind = kind;
	conns[oldest].last_ms = now;
	return &conns[oldest];
}

static u16 l4_sport(const u8 *l4)
{
	return net_ntohs(((const struct udp_hdr *)l4)->sport);
}

static u16 l4_dport(const u8 *l4)
{
	return net_ntohs(((const struct udp_hdr *)l4)->dport);
}

static void l4_set_sport(u8 *l4, u16 port)
{
	((struct udp_hdr *)l4)->sport = net_htons(port);
}

static void l4_set_dport(u8 *l4, u16 port)
{
	((struct udp_hdr *)l4)->dport = net_htons(port);
}

static void rewrite_packet(u8 *frame, u32 hdr_len, u32 payload_len,
			   u32 new_src, u32 new_dst, u16 new_sport,
			   u16 new_dport, u8 proto)
{
	struct ip_hdr *ip = (struct ip_hdr *)(frame + ETH_HDR_LEN);
	u8 *l4 = frame + ETH_HDR_LEN + hdr_len;
	u32 l4len = payload_len;

	if (proto == IP_PROTO_UDP)
		((struct udp_hdr *)l4)->checksum = 0;
	else if (proto == IP_PROTO_TCP)
		((struct tcp_hdr *)l4)->checksum = 0;
	if (new_sport)
		l4_set_sport(l4, new_sport);
	if (new_dport)
		l4_set_dport(l4, new_dport);
	ip->src = new_src;
	ip->dst = new_dst;
	if (proto == IP_PROTO_UDP)
		((struct udp_hdr *)l4)->checksum = 0;
	else if (proto == IP_PROTO_TCP)
		((struct tcp_hdr *)l4)->checksum =
			net_csum_pseudo(new_src, new_dst, proto, l4, l4len);
	ip->checksum = 0;
	ip->checksum = net_csum_fold(net_csum_add(0, ip, hdr_len));
}

static int parse_ipv4(u8 *frame, u32 len, struct ip_hdr **ip_out,
		      u32 *hdr_len, u32 *payload_len)
{
	struct ip_hdr *ip = (struct ip_hdr *)(frame + ETH_HDR_LEN);
	u32 total;
	u32 hlen;

	if (len < ETH_HDR_LEN + sizeof(*ip))
		return -1;
	if (net_ntohs(*(const u16 *)(frame + 12)) != ETH_TYPE_IP)
		return -1;
	if ((ip->version_ihl & 0xf0) != 0x40)
		return -1;
	total = net_ntohs(ip->total_len);
	hlen = (u32)(ip->version_ihl & 0x0f) * 4;
	if (hlen < 20 || total < hlen || ETH_HDR_LEN + total > len)
		return -1;
	if (ip->proto != IP_PROTO_TCP && ip->proto != IP_PROTO_UDP)
		return -1;
	if (total - hlen < (ip->proto == IP_PROTO_TCP ?
			    sizeof(struct tcp_hdr) : sizeof(struct udp_hdr)))
		return -1;
	*ip_out = ip;
	*hdr_len = hlen;
	*payload_len = total - hlen;
	return 0;
}

static void nat_fix_eth(u8 *frame, u32 dst_ip)
{
	struct eth_hdr *eth = (struct eth_hdr *)frame;
	u8 mac[ETH_ALEN];

	if (net_route_mac(dst_ip, mac) == 0) {
		memcpy(eth->dst, mac, ETH_ALEN);
		net_get_mac(eth->src);
	}
}

int net_nat_pre_rx(u8 *frame, u32 len)
{
	struct ip_hdr *ip;
	u32 hlen;
	u32 plen;
	u32 local = net_local_ip();
	u32 mask = net_netmask();
	u16 sport;
	u16 dport;
	int i;

	if (!frame || parse_ipv4(frame, len, &ip, &hlen, &plen) < 0)
		return 0;
	sport = l4_sport(frame + ETH_HDR_LEN + hlen);
	dport = l4_dport(frame + ETH_HDR_LEN + hlen);

	if (ip->dst == local) {
		for (i = 0; i < NET_NAT_MAX_CONNS; i++) {
			struct nat_conn *c = &conns[i];

			if (!c->used || c->kind != 1 || c->proto != ip->proto)
				continue;
			if (c->trans_dst == ip->src && c->trans_dport == sport &&
			    c->trans_sport == dport) {
				rewrite_packet(frame, hlen, plen, c->orig_dst,
					       c->orig_src, c->orig_dport,
					       c->orig_sport, ip->proto);
				c->last_ms = get_jiffies();
				nat_fix_eth(frame, c->orig_src);
				(void)net_send_frame(frame, len);
				return 1;
			}
		}
		for (i = 0; i < forward_count; i++) {
			struct net_nat_forward *f = &forwards[i];
			struct nat_conn *c;

			if (f->proto != ip->proto || f->ext_port != dport ||
			    !f->internal_ip)
				continue;
			c = conn_find_forward(ip->proto, ip->src, sport,
					      f->internal_ip, f->internal_port);
			if (!c) {
				c = conn_alloc(ip->proto, 0);
				c->orig_src = ip->src;
				c->orig_sport = sport;
				c->orig_dst = f->internal_ip;
				c->orig_dport = f->internal_port;
				c->trans_src = local;
				c->trans_sport = f->ext_port;
				c->trans_dst = f->internal_ip;
				c->trans_dport = f->internal_port;
			}
			f->packets++;
			f->bytes += len;
			c->last_ms = get_jiffies();
			c->packets++;
			if (f->internal_ip == local) {
				rewrite_packet(frame, hlen, plen, ip->src,
					       local, 0, f->internal_port,
					       ip->proto);
				return 0;
			}
			rewrite_packet(frame, hlen, plen, ip->src,
				       f->internal_ip, 0, f->internal_port,
				       ip->proto);
			nat_fix_eth(frame, f->internal_ip);
			(void)net_send_frame(frame, len);
			return 1;
		}
		return 0;
	}
	if (ip->src == local || ip->dst == 0xffffffffUL ||
	    (ip->dst & 0xf0) == 0xe0 || ip->dst == (local | ~mask))
		return 0;
	for (i = 0; i < NET_NAT_MAX_CONNS; i++) {
		struct nat_conn *c = &conns[i];

		if (!c->used || c->kind != 0 || c->proto != ip->proto)
			continue;
		if (c->orig_dst == ip->src && c->orig_dport == sport &&
		    c->orig_src == ip->dst && c->orig_sport == dport) {
			rewrite_packet(frame, hlen, plen, c->trans_src,
				       c->orig_src, c->trans_sport,
				       c->orig_sport, ip->proto);
			c->last_ms = get_jiffies();
			nat_fix_eth(frame, c->orig_src);
			(void)net_send_frame(frame, len);
			return 1;
		}
	}
	if ((ip->src & mask) != (local & mask))
		return 0;
	{
		struct nat_conn *c;
		u16 port = next_ephemeral++;

		if (next_ephemeral < 49152)
			next_ephemeral = 49152;
		c = conn_alloc(ip->proto, 1);
		c->orig_src = ip->src;
		c->orig_sport = sport;
		c->orig_dst = ip->dst;
		c->orig_dport = dport;
		c->trans_src = local;
		c->trans_sport = port;
		c->trans_dst = ip->dst;
		c->trans_dport = dport;
		rewrite_packet(frame, hlen, plen, local, ip->dst, port, 0,
			       ip->proto);
		nat_fix_eth(frame, ip->dst);
		(void)net_send_frame(frame, len);
		return 1;
	}
}

int net_nat_post_tx(u8 *frame, u32 len)
{
	struct ip_hdr *ip;
	u32 hlen;
	u32 plen;
	int i;
	u32 local = net_local_ip();

	if (!frame || !net_nat_enabled() ||
	    parse_ipv4(frame, len, &ip, &hlen, &plen) < 0)
		return 0;
	if (ip->src != local)
		return 0;
	for (i = 0; i < NET_NAT_MAX_CONNS; i++) {
		struct nat_conn *c = &conns[i];

		if (!c->used || c->kind != 0 || c->proto != ip->proto)
			continue;
		if (c->orig_dst == local &&
		    c->trans_dport == l4_sport(frame + ETH_HDR_LEN + hlen) &&
		    c->orig_src == ip->dst &&
		    c->orig_sport == l4_dport(frame + ETH_HDR_LEN + hlen)) {
			rewrite_packet(frame, hlen, plen, local, c->orig_src,
				       c->trans_dport, c->orig_sport, ip->proto);
			c->last_ms = get_jiffies();
			return 1;
		}
	}
	return 0;
}
