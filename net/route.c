/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Small destination-prefix route table.  The local subnet is installed
 * as a direct route; a non-zero DHCP gateway installs a default route.
 */

#include <kernel/net.h>
#include <kernel/printk.h>
#include <kernel/string.h>
#include <kernel/types.h>

#define ROUTE_SLOTS	8

struct route_entry {
	int used;
	u32 dst;
	u32 mask;
	u32 gateway;
};

static struct route_entry routes[ROUTE_SLOTS];

static int prefix_bits(u32 mask)
{
	int bits = 0;

	while (mask) {
		bits += (int)(mask & 1);
		mask >>= 1;
	}
	return bits;
}

static int valid_prefix_mask(u32 mask)
{
	return (mask & (mask + 1)) == 0;
}

void net_route_reset(void)
{
	memset(routes, 0, sizeof(routes));
}

int net_route_add(u32 dst, u32 mask, u32 gateway)
{
	int i;
	int free_slot = -1;
	u32 network = dst & mask;

	if (!valid_prefix_mask(mask))
		return -1;

	for (i = 0; i < ROUTE_SLOTS; i++) {
		if (routes[i].used && routes[i].dst == network &&
		    routes[i].mask == mask) {
			routes[i].gateway = gateway;
			return 0;
		}
		if (!routes[i].used && free_slot < 0)
			free_slot = i;
	}

	if (free_slot < 0)
		return -1;
	routes[free_slot].used = 1;
	routes[free_slot].dst = network;
	routes[free_slot].mask = mask;
	routes[free_slot].gateway = gateway;
	return 0;
}

int net_route_lookup(u32 dst, u32 *nexthop)
{
	int i;
	int best = -1;
	int best_bits = -1;

	for (i = 0; i < ROUTE_SLOTS; i++) {
		int bits;

		if (!routes[i].used)
			continue;
		if ((dst & routes[i].mask) != (routes[i].dst & routes[i].mask))
			continue;
		bits = prefix_bits(routes[i].mask);
		if (bits > best_bits) {
			best = i;
			best_bits = bits;
		}
	}

	if (best < 0)
		return -1;
	if (!nexthop)
		return -1;
	*nexthop = routes[best].gateway ? routes[best].gateway : dst;
	return 0;
}

void net_route_show(void)
{
	int i;
	char dstbuf[24];
	char maskbuf[24];
	char gwbuf[24];

	for (i = 0; i < ROUTE_SLOTS; i++) {
		if (!routes[i].used)
			continue;
		net_format_ip(routes[i].dst, dstbuf, sizeof(dstbuf));
		net_format_ip(routes[i].mask, maskbuf, sizeof(maskbuf));
		net_format_ip(routes[i].gateway, gwbuf, sizeof(gwbuf));
		printk("route: %s/%s via %s\n", dstbuf, maskbuf,
		       routes[i].gateway ? gwbuf : "direct");
	}
}
