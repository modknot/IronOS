/* SPDX-License-Identifier: GPL-2.0 */
/*
 * UDP demultiplexing.  A small fixed port table keeps DNS, DHCP and user
 * datagrams from stealing each other's receive slots.
 */

#include <kernel/net.h>
#include <kernel/string.h>
#include <kernel/timer.h>
#include <kernel/types.h>

#define UDP_RX_MAX	512
#define UDP_SLOTS	4

struct udp_slot {
	int valid;
	int bound;
	int permanent;
	u16 local_port;
	u32 ip;
	u16 port;
	u32 len;
	u8 data[UDP_RX_MAX];
};

static struct udp_slot udp_slots[UDP_SLOTS];

static struct udp_slot *slot_for_port(u16 port)
{
	int i;

	for (i = 0; i < UDP_SLOTS; i++) {
		if (udp_slots[i].bound && udp_slots[i].local_port == port)
			return &udp_slots[i];
	}
	return NULL;
}

int net_udp_bind(u16 port)
{
	int i;
	struct udp_slot *slot;

	if (!port)
		return -1;
	slot = slot_for_port(port);
	if (slot) {
		slot->permanent = 1;
		return 0;
	}

	for (i = 0; i < UDP_SLOTS; i++) {
		if (!udp_slots[i].bound) {
			udp_slots[i].bound = 1;
			udp_slots[i].permanent = 1;
			udp_slots[i].local_port = port;
			udp_slots[i].valid = 0;
			return 0;
		}
	}
	return -1;
}

void net_udp_unbind(u16 port)
{
	struct udp_slot *slot = slot_for_port(port);

	if (!slot)
		return;
	memset(slot, 0, sizeof(*slot));
}

void net_udp_flush(void)
{
	int i;

	for (i = 0; i < UDP_SLOTS; i++) {
		udp_slots[i].valid = 0;
		if (!udp_slots[i].permanent)
			memset(&udp_slots[i], 0, sizeof(udp_slots[i]));
	}
}

int net_udp_send(u32 ip, u16 dport, u16 sport, const void *data, u32 len)
{
	u8 pkt[NET_MTU];
	struct udp_hdr *udp = (struct udp_hdr *)pkt;
	u32 total = 8 + len;
	u16 csum;

	if (!net_ready() || !net_local_ip() || (!data && len) ||
	    !dport || !sport || len > NET_MTU - 20 - 8)
		return -1;

	memset(udp, 0, sizeof(*udp));
	udp->sport = net_htons(sport);
	udp->dport = net_htons(dport);
	udp->len = net_htons((u16)total);

	if (len)
		memcpy(pkt + 8, data, len);

	csum = net_csum_pseudo(net_local_ip(), ip, IP_PROTO_UDP, pkt, total);
	if (csum == 0)
		csum = 0xffff;
	udp->checksum = csum;

	return ip_send(ip, IP_PROTO_UDP, pkt, total);
}

void udp_input(const u8 *pkt, u32 len, u32 src, u32 dst)
{
	const struct udp_hdr *udp = (const struct udp_hdr *)pkt;
	struct udp_slot *slot;
	u32 ulen;
	u16 dport;

	if (len < sizeof(*udp))
		return;
	if (src == 0 ||
	    (dst != net_local_ip() && dst != 0xffffffffUL &&
	     dst != (net_local_ip() | ~net_netmask())))
		return;

	ulen = net_ntohs(udp->len);
	if (ulen < 8 || ulen > len)
		return;

	if (udp->checksum != 0) {
		if (net_csum_pseudo(src, dst, IP_PROTO_UDP, pkt, ulen) != 0)
			return;
	}

	dport = net_ntohs(udp->dport);
	if (!dport)
		return;
	slot = slot_for_port(dport);
	if (!slot) {
		int i;

		for (i = 0; i < UDP_SLOTS; i++) {
			if (!udp_slots[i].bound) {
				slot = &udp_slots[i];
				slot->bound = 1;
				slot->permanent = 0;
				slot->local_port = dport;
				break;
			}
		}
	}
	if (!slot)
		return;

	slot->valid = 1;
	slot->ip = src;
	slot->port = net_ntohs(udp->sport);
	slot->len = ulen - 8;
	if (slot->len > UDP_RX_MAX)
		slot->len = UDP_RX_MAX;
	memcpy(slot->data, pkt + 8, slot->len);
}

static int udp_recv_slot(struct udp_slot *slot, u32 *ip, u16 *port,
			 void *buf, u32 max)
{
	u32 copy;

	if (!slot || !slot->valid)
		return -1;
	if (ip)
		*ip = slot->ip;
	if (port)
		*port = slot->port;
	copy = slot->len;
	if (copy > max)
		copy = max;
	memcpy(buf, slot->data, copy);
	slot->valid = 0;
	if (!slot->permanent)
		memset(slot, 0, sizeof(*slot));
	return (int)copy;
}

int net_udp_recv_on(u16 local_port, u32 *ip, u16 *port, void *buf, u32 max,
		    u32 timeout_ms)
{
	u64 deadline = get_jiffies() + timeout_ms;

	while (get_jiffies() < deadline) {
		struct udp_slot *slot = slot_for_port(local_port);

		if (slot && slot->valid)
			return udp_recv_slot(slot, ip, port, buf, max);
		net_poll();
	}

	return -1;
}

int net_udp_recv(u32 *ip, u16 *port, void *buf, u32 max, u32 timeout_ms)
{
	u64 deadline = get_jiffies() + timeout_ms;
	int i;

	while (get_jiffies() < deadline) {
		for (i = 0; i < UDP_SLOTS; i++) {
			if (udp_slots[i].valid)
				return udp_recv_slot(&udp_slots[i], ip, port,
						     buf, max);
		}
		net_poll();
	}

	return -1;
}
