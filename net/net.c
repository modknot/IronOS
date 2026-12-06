/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Device registration, frame I/O and the receive dispatch.
 */

#include <kernel/net.h>
#include <kernel/string.h>
#include <kernel/types.h>

static struct net_stats stats;
static const struct netdev_ops *netdev;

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
		struct eth_hdr *eth = (struct eth_hdr *)frame;

		if (len < ETH_HDR_LEN) {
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
		default:
			stats.rx_dropped++;
			break;
		}
	}
}

int net_send_frame(const void *frame, u32 len)
{
	if (!net_ready())
		return -1;

	stats.tx_packets++;
	stats.tx_bytes += len;

	return netdev->send(frame, len);
}
