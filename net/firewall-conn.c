/* SPDX-License-Identifier: GPL-2.0 */
#include <kernel/printk.h>
#include <kernel/string.h>
#include <kernel/timer.h>
#include <kernel/types.h>

#include "firewall.h"

struct fw_conn {
	u8 used;
	u8 family;
	u8 proto;
	u8 tcp_state;
	u16 sport;
	u16 dport;
	u64 last_seen;
	u32 seq[2];
	u8 has_seq[2];
	u8 pad[2];
	u8 src[16];
	u8 dst[16];
};

static struct fw_conn fw_conns[NET_FW_MAX_CONNS];
static int fw_conn_count;

static const char *proto_name(u8 proto)
{
	if (proto == NET_FW_PROTO_TCP)
		return "tcp";
	if (proto == NET_FW_PROTO_UDP)
		return "udp";
	if (proto == NET_FW_PROTO_ICMP)
		return "icmp";
	if (proto == NET_FW_PROTO_ICMPV6)
		return "icmpv6";
	return "ip";
}

static u64 conn_timeout_ms(u8 proto)
{
	if (proto == NET_FW_PROTO_TCP)
		return 600000;
	if (proto == NET_FW_PROTO_UDP)
		return 60000;
	if (proto == NET_FW_PROTO_ICMP || proto == NET_FW_PROTO_ICMPV6)
		return 30000;
	return 60000;
}

void net_fw_conn_init(void)
{
	memset(fw_conns, 0, sizeof(fw_conns));
	fw_conn_count = 0;
}

void net_fw_conn_expire(void)
{
	u64 now = get_jiffies();
	int i;

	for (i = 0; i < NET_FW_MAX_CONNS; i++) {
		struct fw_conn *c = &fw_conns[i];

		if (!c->used)
			continue;
		if (now - c->last_seen > conn_timeout_ms(c->proto)) {
			c->used = 0;
			fw_conn_count--;
		}
	}
}

static int conn_match(const struct fw_conn *c, const struct net_fw_packet *pkt,
		      int reverse)
{
	u32 alen = pkt->family == 4 ? 4 : 16;
	const u8 *src = reverse ? pkt->dst : pkt->src;
	const u8 *dst = reverse ? pkt->src : pkt->dst;
	u16 sport = reverse ? pkt->dport : pkt->sport;
	u16 dport = reverse ? pkt->sport : pkt->dport;

	if (c->family != pkt->family || c->proto != pkt->proto)
		return 0;
	if (memcmp(c->src, src, alen) || memcmp(c->dst, dst, alen))
		return 0;
	if (c->sport != sport || c->dport != dport)
		return 0;
	return 1;
}

int net_fw_conn_lookup(const struct net_fw_packet *pkt)
{
	u64 now = get_jiffies();
	int i;

	net_fw_conn_expire();
	for (i = 0; i < NET_FW_MAX_CONNS; i++) {
		struct fw_conn *c = &fw_conns[i];

		if (!c->used)
			continue;
		{
			int rev = !conn_match(c, pkt, 0);
			int dir;

			if (!conn_match(c, pkt, 0) && !conn_match(c, pkt, 1))
				continue;
			dir = rev;
			if (c->proto == NET_FW_PROTO_TCP && pkt->tcp_flags) {
				s32 diff;

				if (pkt->tcp_flags & TCP_RST) {
					c->last_seen = now;
					return 1;
				}
				if (!c->has_seq[dir]) {
					c->seq[dir] = pkt->tcp_seq;
					c->has_seq[dir] = 1;
				}
				diff = (s32)(pkt->tcp_seq - c->seq[dir]);
				if (diff < -65535 || diff > 1048576)
					return 0;
				if (diff >= 0) {
					u32 adv = pkt->payload_len;

					if (pkt->tcp_flags & TCP_SYN)
						adv++;
					if (pkt->tcp_flags & TCP_FIN)
						adv++;
					c->seq[dir] = pkt->tcp_seq + adv;
				}
				if ((pkt->tcp_flags & (TCP_SYN | TCP_ACK)) ==
				    (TCP_SYN | TCP_ACK) && c->tcp_state == 1)
					c->tcp_state = 2;
			}
			c->last_seen = now;
			return 1;
		}
	}
	return 0;
}

void net_fw_conn_create(const struct net_fw_packet *pkt)
{
	u64 now = get_jiffies();
	struct fw_conn *slot = 0;
	int i;

	net_fw_conn_expire();
	for (i = 0; i < NET_FW_MAX_CONNS; i++) {
		struct fw_conn *c = &fw_conns[i];

		if (!c->used)
			continue;
		if (conn_match(c, pkt, 0) || conn_match(c, pkt, 1)) {
			c->last_seen = now;
			return;
		}
		if (!slot || c->last_seen < slot->last_seen)
			slot = c;
	}
	for (i = 0; i < NET_FW_MAX_CONNS; i++) {
		if (!fw_conns[i].used) {
			slot = &fw_conns[i];
			fw_conn_count++;
			break;
		}
	}
	if (!slot)
		return;
	memset(slot, 0, sizeof(*slot));
	slot->used = 1;
	slot->family = pkt->family;
	slot->proto = pkt->proto;
	slot->sport = pkt->sport;
	slot->dport = pkt->dport;
	slot->last_seen = now;
	memcpy(slot->src, pkt->src, 16);
	memcpy(slot->dst, pkt->dst, 16);
	if (pkt->proto == NET_FW_PROTO_TCP && (pkt->tcp_flags & TCP_SYN)) {
		slot->tcp_state = 1;
		slot->seq[0] = pkt->tcp_seq + 1;
		slot->has_seq[0] = 1;
	}
}

int net_fw_conn_get_count(void)
{
	net_fw_conn_expire();
	return fw_conn_count;
}

int net_fw_conn_format(char *out, size_t outlen)
{
	u64 now = get_jiffies();
	size_t used;
	int i;
	int shown = 0;

	if (!out || !outlen)
		return 0;
	net_fw_conn_expire();
	out[0] = '\0';
	snprintf(out, outlen, "connections: %d\n", fw_conn_count);
	used = strlen(out);
	for (i = 0; i < NET_FW_MAX_CONNS && used + 1 < outlen; i++) {
		struct fw_conn *c = &fw_conns[i];
		char src[56], dst[56];
		int n;

		if (!c->used)
			continue;
		if (shown >= 16)
			break;
		net_fw_format_addr(c->family, c->src, c->family == 4 ? 32 : 128,
				   src, sizeof(src));
		net_fw_format_addr(c->family, c->dst, c->family == 4 ? 32 : 128,
				   dst, sizeof(dst));
		if (c->proto == NET_FW_PROTO_TCP || c->proto == NET_FW_PROTO_UDP)
			n = snprintf(out + used, outlen - used,
				     "  %d: %s %s:%u -> %s:%u age %llus\n",
				     shown + 1, proto_name(c->proto), src,
				     (unsigned int)c->sport, dst,
				     (unsigned int)c->dport,
				     (unsigned long long)((now - c->last_seen) / HZ));
		else
			n = snprintf(out + used, outlen - used,
				     "  %d: %s %s -> %s age %llus\n",
				     shown + 1, proto_name(c->proto), src, dst,
				     (unsigned long long)((now - c->last_seen) / HZ));
		if (n <= 0)
			break;
		used += (size_t)n;
		if (used >= outlen)
			used = outlen - 1;
		shown++;
	}
	return (int)used;
}

int net_fw_conn_validate(const struct net_fw_packet *pkt)
{
	int i;

	if (!pkt || pkt->proto != NET_FW_PROTO_TCP)
		return 1;
	for (i = 0; i < NET_FW_MAX_CONNS; i++) {
		struct fw_conn *c = &fw_conns[i];
		int rev;
		s32 diff;

		if (!c->used || c->proto != NET_FW_PROTO_TCP)
			continue;
		rev = conn_match(c, pkt, 0) ? 0 : 1;
		if (!conn_match(c, pkt, 0) && !conn_match(c, pkt, 1))
			continue;
		if (!c->has_seq[rev])
			return 1;
		diff = (s32)(pkt->tcp_seq - c->seq[rev]);
		return diff >= -65535 && diff <= 1048576;
	}
	return 1;
}
