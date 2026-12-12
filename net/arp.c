/* SPDX-License-Identifier: GPL-2.0 */

#include <kernel/net.h>
#include <kernel/string.h>
#include <kernel/timer.h>
#include <kernel/types.h>

#define ARP_CACHE_SIZE	8
#define ARP_ENTRY_TTL	30000	/* ms */

struct arp_entry {
	int valid;
	u32 ip;
	u8 mac[ETH_ALEN];
	u64 updated;
};

static struct arp_entry arp_cache[ARP_CACHE_SIZE];

static struct arp_entry *arp_lookup(u32 ip)
{
	int i;

	for (i = 0; i < ARP_CACHE_SIZE; i++) {
		if (arp_cache[i].valid && arp_cache[i].ip == ip) {
			if (get_jiffies() - arp_cache[i].updated > ARP_ENTRY_TTL)
				arp_cache[i].valid = 0;
			else
				return &arp_cache[i];
		}
	}

	return NULL;
}

static void arp_store(u32 ip, const u8 *mac)
{
	int i;
	int slot = -1;

	for (i = 0; i < ARP_CACHE_SIZE; i++) {
		if (arp_cache[i].valid && arp_cache[i].ip == ip) {
			slot = i;
			break;
		}
		if (!arp_cache[i].valid && slot < 0)
			slot = i;
	}

	if (slot < 0) {
		u64 oldest = arp_cache[0].updated;

		slot = 0;
		for (i = 1; i < ARP_CACHE_SIZE; i++) {
			if (arp_cache[i].updated < oldest) {
				oldest = arp_cache[i].updated;
				slot = i;
			}
		}
	}

	arp_cache[slot].valid = 1;
	arp_cache[slot].ip = ip;
	memcpy(arp_cache[slot].mac, mac, ETH_ALEN);
	arp_cache[slot].updated = get_jiffies();
}

static int arp_send_request(u32 ip)
{
	u8 frame[60];
	struct eth_hdr *eth = (struct eth_hdr *)frame;
	struct arp_hdr *arp = (struct arp_hdr *)(frame + ETH_HDR_LEN);
	u8 mac[ETH_ALEN];
	int i;

	memset(frame, 0, sizeof(frame));
	net_get_mac(mac);

	for (i = 0; i < ETH_ALEN; i++) {
		eth->dst[i] = 0xff;
		eth->src[i] = mac[i];
	}
	eth->type = net_htons(ETH_TYPE_ARP);

	arp->hw_type = net_htons(1);
	arp->proto_type = net_htons(ETH_TYPE_IP);
	arp->hw_len = ETH_ALEN;
	arp->proto_len = 4;
	arp->opcode = net_htons(1);
	memcpy(arp->sender_mac, mac, ETH_ALEN);
	arp->sender_ip = net_local_ip();
	memset(arp->target_mac, 0, ETH_ALEN);
	arp->target_ip = ip;

	return net_send_frame(frame, sizeof(frame));
}

int net_arp_resolve(u32 ip, u8 mac[ETH_ALEN], u32 timeout_ms)
{
	struct arp_entry *entry;
	u64 deadline;
	u64 next_request;
	u32 nexthop;

	if (!mac)
		return -1;

	if (net_route_lookup(ip, &nexthop) == 0)
		ip = nexthop;

	entry = arp_lookup(ip);
	if (entry) {
		memcpy(mac, entry->mac, ETH_ALEN);
		return 0;
	}

	deadline = get_jiffies() + timeout_ms;
	next_request = 0;
	while (get_jiffies() < deadline) {
		if (get_jiffies() >= next_request) {
			if (arp_send_request(ip) < 0)
				return -1;
			next_request = get_jiffies() + 250;
		}

		entry = arp_lookup(ip);
		if (entry) {
			memcpy(mac, entry->mac, ETH_ALEN);
			return 0;
		}
		net_poll();
	}

	return -1;
}

void arp_input(const u8 *frame, u32 len)
{
	const struct eth_hdr *eth = (const struct eth_hdr *)frame;
	const struct arp_hdr *arp =
		(const struct arp_hdr *)(frame + ETH_HDR_LEN);
	u8 mac[ETH_ALEN];
	u8 reply[60];
	struct eth_hdr *reth = (struct eth_hdr *)reply;
	struct arp_hdr *rarp = (struct arp_hdr *)(reply + ETH_HDR_LEN);

	if (len < ETH_HDR_LEN + sizeof(struct arp_hdr))
		return;
	if (net_ntohs(arp->hw_type) != 1 ||
	    net_ntohs(arp->proto_type) != ETH_TYPE_IP ||
	    arp->hw_len != ETH_ALEN || arp->proto_len != 4 ||
	    arp->sender_ip == 0 || (arp->sender_mac[0] & 1))
		return;

	arp_store(arp->sender_ip, arp->sender_mac);

	if (net_ntohs(arp->opcode) == 2) {
		if (arp->target_ip != net_local_ip())
			return;
		return;
	}

	if (net_ntohs(arp->opcode) != 1 || arp->target_ip != net_local_ip())
		return;

	/* Reply to the request with our MAC. */
	memset(reply, 0, sizeof(reply));
	net_get_mac(mac);
	memcpy(reth->dst, eth->src, ETH_ALEN);
	memcpy(reth->src, mac, ETH_ALEN);
	reth->type = net_htons(ETH_TYPE_ARP);

	rarp->hw_type = net_htons(1);
	rarp->proto_type = net_htons(ETH_TYPE_IP);
	rarp->hw_len = ETH_ALEN;
	rarp->proto_len = 4;
	rarp->opcode = net_htons(2);
	memcpy(rarp->sender_mac, mac, ETH_ALEN);
	rarp->sender_ip = net_local_ip();
	memcpy(rarp->target_mac, arp->sender_mac, ETH_ALEN);
	rarp->target_ip = arp->sender_ip;

	net_send_frame(reply, sizeof(reply));
}
