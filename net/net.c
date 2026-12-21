/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Device registration, frame I/O and the receive dispatch.
 */

#include <kernel/firewall.h>
#include <kernel/net.h>
#include <kernel/net_nat.h>
#include <kernel/string.h>
#include <kernel/types.h>

static struct net_stats stats;
static const struct netdev_ops *netdev;

static int eth_frame_for_us(const struct eth_hdr *eth)
{
	u8 mac[ETH_ALEN];
	int i;

	if (eth->dst[0] & 1) {
		for (i = 0; i < ETH_ALEN; i++) {
			if (eth->dst[i] != 0xff)
				return 0;
		}
		return 1;
	}

	net_get_mac(mac);
	for (i = 0; i < ETH_ALEN; i++) {
		if (eth->dst[i] != mac[i])
			return 0;
	}
	return 1;
}

int net_register_device(const struct netdev_ops *ops)
{
	if (!ops || !ops->send || !ops->receive || !ops->get_mac)
		return -1;
	if (netdev)
		return -1;

	netdev = ops;
	return 0;
}

const char *net_device_name(void)
{
	return netdev ? netdev->name : "none";
}

int net_ready(void)
{
	return netdev != NULL;
}

void net_get_mac(u8 mac[ETH_ALEN])
{
	if (netdev)
		netdev->get_mac(mac);
	else
		memset(mac, 0, ETH_ALEN);
}

int net_receive_raw(const u8 **frame, u32 *len)
{
	int rc;

	if (!netdev)
		return -1;

	rc = netdev->receive(frame, len);
	if (rc == 0) {
		stats.rx_packets++;
		stats.rx_bytes += *len;
	}
	return rc;
}

const struct net_stats *net_stats(void)
{
	return &stats;
}

void net_poll(void)
{
	const u8 *frame;
	u32 len;

	while (net_ready() && net_receive_raw(&frame, &len) == 0) {
		struct eth_hdr *eth;
		u8 rxcopy[NET_FRAME_MAX];

		if (len < ETH_HDR_LEN || len > NET_FRAME_MAX) {
			stats.rx_dropped++;
			continue;
		}
		memcpy(rxcopy, frame, len);
		eth = (struct eth_hdr *)rxcopy;
		if (!eth_frame_for_us(eth) && !net_nat_enabled()) {
			stats.rx_dropped++;
			continue;
		}
		if (net_ntohs(eth->type) == ETH_TYPE_IP) {
			int nat = net_nat_pre_rx(rxcopy, len);

			if (nat == 1)
				continue;
		}
		frame = rxcopy;
		eth = (struct eth_hdr *)rxcopy;
		if (!eth_frame_for_us(eth)) {
			stats.rx_dropped++;
			continue;
		}
		if (!net_fw_filter_frame(frame, len, 0)) {
			stats.rx_dropped++;
			continue;
		}

		switch (net_ntohs(eth->type)) {
		case ETH_TYPE_ARP:
			arp_input(frame, len);
			break;
		case ETH_TYPE_IP:
			ip_input(frame, len);
			break;
		case ETH_TYPE_IPV6:
			ipv6_input(frame, len);
			break;
		default:
			stats.rx_dropped++;
			break;
		}
	}
}

int net_send_frame(const void *frame, u32 len)
{
	u8 copy[NET_FRAME_MAX];
	int rc;

	if (!net_ready())
		return -1;

	if (!frame || len < ETH_HDR_LEN || len > NET_FRAME_MAX)
		return -1;
	memcpy(copy, frame, len);
	if (net_nat_post_tx(copy, len))
		frame = copy;
	if (!net_fw_filter_frame(frame, len, 1))
		return -1;

	rc = netdev->send(frame, len);
	if (rc < 0) {
		stats.tx_errors++;
		return rc;
	}

	stats.tx_packets++;
	stats.tx_bytes += len;
	return 0;
}
