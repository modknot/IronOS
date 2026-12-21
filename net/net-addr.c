/* SPDX-License-Identifier: GPL-2.0 */

#include <kernel/firewall.h>
#include <kernel/net_nat.h>
#include <kernel/net.h>
#include <kernel/net_svc.h>
#include <kernel/printk.h>
#include <kernel/string.h>
#include <kernel/types.h>

static u32 local_ip = 0x0f02000a;	/* 10.0.2.15 */
static u32 netmask = 0x00ffffff;	/* 255.255.255.0 */
static u32 gateway = 0x0202000a;	/* 10.0.2.2 */
static u32 dns_server = 0x0302000a;	/* 10.0.2.3 */

int net_init(void)
{
	int rc;

	net_fw_init();
	net_nat_init();
	if (net_fw_load() == 0)
		printk("net: firewall configuration restored\n");
	if (net_nat_load() == 0 && net_nat_count() > 0)
		printk("net: NAT port forwarding restored\n");

	rc = rtl8168_init();
	if (rc < 0)
		rc = virtio_net_init();
	if (rc < 0)
		return -1;

	printk("net: device %s\n", net_device_name());

	/*
	 * Try DHCP first; QEMU slirp and a real wired LAN both answer.
	 * Keep the legacy 10.0.2.x fallback only for virtio-net so the
	 * QEMU test setup still boots without a DHCP server.
	 */
	if (net_dhcp_configure() < 0) {
		if (!strcmp(net_device_name(), "virtio-net")) {
			net_set_ip(0x0f02000a, 0x00ffffff, 0x0202000a,
				   0x0302000a);
			printk("net: DHCP failed, using QEMU static address\n");
		} else {
			net_set_ip(0, 0, 0, 0);
			printk("net: DHCP failed, interface has no address\n");
		}
	}

	printk("net: ip %u.%u.%u.%u/%u.%u.%u.%u gateway %u.%u.%u.%u\n",
	       (unsigned int)(local_ip & 0xff),
	       (unsigned int)((local_ip >> 8) & 0xff),
	       (unsigned int)((local_ip >> 16) & 0xff),
	       (unsigned int)((local_ip >> 24) & 0xff),
	       (unsigned int)(netmask & 0xff),
	       (unsigned int)((netmask >> 8) & 0xff),
	       (unsigned int)((netmask >> 16) & 0xff),
	       (unsigned int)((netmask >> 24) & 0xff),
	       (unsigned int)(gateway & 0xff),
	       (unsigned int)((gateway >> 8) & 0xff),
	       (unsigned int)((gateway >> 16) & 0xff),
	       (unsigned int)((gateway >> 24) & 0xff));

	return 0;
}

u32 net_local_ip(void)
{
	return local_ip;
}

u32 net_netmask(void)
{
	return netmask;
}

u32 net_gateway_ip(void)
{
	return gateway;
}

u32 net_dns_ip(void)
{
	return dns_server;
}

void net_set_ip(u32 ip, u32 mask, u32 gw, u32 dns)
{
	local_ip = ip;
	netmask = mask;
	gateway = gw;
	dns_server = dns;

	net_route_reset();
	if (ip && mask)
		(void)net_route_add(ip & mask, mask, 0);
	if (gw)
		(void)net_route_add(0, 0, gw);
}

void net_print_info(void)
{
	u8 mac[ETH_ALEN];

	if (!net_ready()) {
		printk("net: device not ready\n");
		return;
	}

	net_get_mac(mac);
	printk("device: %s\n", net_device_name());
	printk("mac:    %02x:%02x:%02x:%02x:%02x:%02x\n",
	       (unsigned int)mac[0], (unsigned int)mac[1],
	       (unsigned int)mac[2], (unsigned int)mac[3],
	       (unsigned int)mac[4], (unsigned int)mac[5]);
	printk("ip:     %u.%u.%u.%u\n",
	       (unsigned int)(local_ip & 0xff),
	       (unsigned int)((local_ip >> 8) & 0xff),
	       (unsigned int)((local_ip >> 16) & 0xff),
	       (unsigned int)((local_ip >> 24) & 0xff));
	printk("mask:   %u.%u.%u.%u\n",
	       (unsigned int)(netmask & 0xff),
	       (unsigned int)((netmask >> 8) & 0xff),
	       (unsigned int)((netmask >> 16) & 0xff),
	       (unsigned int)((netmask >> 24) & 0xff));
	printk("gw:     %u.%u.%u.%u  dns %u.%u.%u.%u\n",
	       (unsigned int)(gateway & 0xff),
	       (unsigned int)((gateway >> 8) & 0xff),
	       (unsigned int)((gateway >> 16) & 0xff),
	       (unsigned int)((gateway >> 24) & 0xff),
	       (unsigned int)(dns_server & 0xff),
	       (unsigned int)((dns_server >> 8) & 0xff),
	       (unsigned int)((dns_server >> 16) & 0xff),
	       (unsigned int)((dns_server >> 24) & 0xff));
	net_route_show();
	{
		u32 lease = net_dhcp_lease_seconds();

		if (lease)
			printk("lease:  %u seconds\n", (unsigned int)lease);
	}
	net_print_stats();
}

void net_print_stats(void)
{
	const struct net_stats *st = net_stats();

	printk("rx: %llu packets, %llu bytes, %llu dropped\n",
	       (unsigned long long)st->rx_packets,
	       (unsigned long long)st->rx_bytes,
	       (unsigned long long)st->rx_dropped);
	printk("tx: %llu packets, %llu bytes, %llu errors\n",
	       (unsigned long long)st->tx_packets,
	       (unsigned long long)st->tx_bytes,
	       (unsigned long long)st->tx_errors);
}

int net_parse_ip(const char *s, u32 *out)
{
	u8 parts[4];
	int n = 0;
	const char *p = s;

	memset(parts, 0, sizeof(parts));

	while (*p && n < 4) {
		unsigned int v = 0;

		if (*p < '0' || *p > '9')
			return -1;
		while (*p >= '0' && *p <= '9') {
			v = v * 10 + (unsigned int)(*p - '0');
			if (v > 255)
				return -1;
			p++;
		}
		parts[n++] = (u8)v;
		if (*p == '.') {
			p++;
			continue;
		}
		break;
	}

	if (n != 4 || *p != '\0')
		return -1;

	*out = net_ip4(parts[0], parts[1], parts[2], parts[3]);
	return 0;
}

void net_format_ip(u32 ip, char *buf, u32 size)
{
	snprintf(buf, size, "%u.%u.%u.%u",
		 (unsigned int)(ip & 0xff),
		 (unsigned int)((ip >> 8) & 0xff),
		 (unsigned int)((ip >> 16) & 0xff),
		 (unsigned int)((ip >> 24) & 0xff));
}
