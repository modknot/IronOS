/* SPDX-License-Identifier: GPL-2.0 */

#include <kernel/net.h>
#include <kernel/printk.h>
#include <kernel/string.h>
#include <kernel/timer.h>
#include <kernel/types.h>

#include "dhcp-priv.h"

static u8 packet[700];
static u32 dhcp_active_xid = DHCP_XID;
static const u8 dhcp_cookie[4] = { 0x63, 0x82, 0x53, 0x63 };

static u32 dhcp_xid(void)
{
	return dhcp_active_xid;
}

static int dhcp_build(u8 type, u32 requested_ip, u32 server_ip, u32 src_ip,
		      u32 *len)
{
	u8 mac[ETH_ALEN];
	struct eth_hdr *eth = (struct eth_hdr *)packet;
	u8 *ip = packet + ETH_HDR_LEN;
	u8 *udp = ip + 20;
	u8 *dhcp = udp + 8;
	u8 *opt;
	u32 total;
	u32 dst_ip = net_ip4(255, 255, 255, 255);

	memset(packet, 0, sizeof(packet));
	net_get_mac(mac);

	memset(eth->dst, 0xff, ETH_ALEN);
	memcpy(eth->src, mac, ETH_ALEN);
	eth->type = net_htons(ETH_TYPE_IP);

	if (type == DHCP_RELEASE && server_ip) {
		u8 srv_mac[ETH_ALEN];

		dst_ip = server_ip;
		if (net_arp_resolve(server_ip, srv_mac, 1000) == 0)
			memcpy(eth->dst, srv_mac, ETH_ALEN);
	}

	ip[0] = 0x45;
	ip[1] = 0;
	ip[2] = 0;		/* filled after the DHCP length is known */
	ip[3] = 0;
	ip[4] = 0x12;
	ip[5] = 0x34;
	ip[6] = 0;
	ip[7] = 0;
	ip[8] = 64;
	ip[9] = IP_PROTO_UDP;
	ip[10] = 0;
	ip[11] = 0;
	*(u32 *)(ip + 12) = src_ip;
	*(u32 *)(ip + 16) = dst_ip;

	udp[0] = 0;
	udp[1] = 68;
	udp[2] = 0;
	udp[3] = 67;

	dhcp[0] = 1;			/* BOOTREQUEST */
	dhcp[1] = 1;			/* Ethernet */
	dhcp[2] = 6;
	dhcp[3] = 0;
	*(u32 *)(dhcp + 4) = dhcp_xid();
	*(u16 *)(dhcp + 8) = 0;
	*(u16 *)(dhcp + 10) = net_htons(0x8000);
	if (type == DHCP_RELEASE)
		*(u32 *)(dhcp + 12) = requested_ip;
	memcpy(dhcp + 28, mac, ETH_ALEN);
	memcpy(dhcp + 236, dhcp_cookie, sizeof(dhcp_cookie));

	opt = dhcp + 240;
	*opt++ = 53;
	*opt++ = 1;
	*opt++ = type;

	*opt++ = 12;
	*opt++ = 6;
	memcpy(opt, "ironos", 6);
	opt += 6;

	if (requested_ip) {
		*opt++ = 50;
		*opt++ = 4;
		*(u32 *)opt = requested_ip;
		opt += 4;
	}

	if (server_ip) {
		*opt++ = 54;
		*opt++ = 4;
		*(u32 *)opt = server_ip;
		opt += 4;
	}

	*opt++ = 55;
	*opt++ = 5;
	*opt++ = 1;
	*opt++ = 3;
	*opt++ = 6;
	*opt++ = 51;
	*opt++ = 54;
	*opt++ = 255;

	total = (u32)(opt - dhcp);

	udp[4] = (u8)((8 + total) >> 8);
	udp[5] = (u8)(8 + total);
	udp[6] = 0;
	udp[7] = 0;

	*(u16 *)(ip + 2) = net_htons((u16)(20 + 8 + total));
	*(u16 *)(ip + 10) = net_csum_fold(net_csum_add(0, ip, 20));

	*len = ETH_HDR_LEN + 20 + 8 + total;
	return 0;
}

int dhcp_send(u8 type, u32 requested_ip, u32 server_ip, int use_lease_source)
{
	u32 len;
	int ret;

	dhcp_active_xid = (DHCP_XID & 0xffff0000u) |
			  (u32)(get_jiffies() & 0xffffu);
	dhcp_build(type, requested_ip, server_ip,
		   use_lease_source ? net_local_ip() : 0, &len);
	ret = net_send_frame(packet, len);
	if (ret < 0)
		printk("dhcp: send failed\n");
	return ret;
}

static const u8 *dhcp_options(const u8 *dhcp, u32 dhcp_len, u32 *opts_len)
{
	u32 fixed = 240;

	if (dhcp_len < fixed + 4)
		return NULL;
	if (memcmp(dhcp + 236, dhcp_cookie, sizeof(dhcp_cookie)))
		return NULL;
	*opts_len = dhcp_len - fixed;
	return dhcp + fixed;
}

static void dhcp_parse_options(const u8 *opts, u32 len, struct dhcp_offer *o)
{
	u32 i = 0;

	while (i < len && opts[i] != 255) {
		u8 code = opts[i];
		u8 olen;

		if (code == 0) {
			i++;
			continue;
		}
		if (i + 1 >= len)
			break;
		olen = opts[i + 1];
		if (i + 2 + olen > len)
			break;

		switch (code) {
		case 1:
			if (olen == 4) {
				o->mask = *(const u32 *)(opts + i + 2);
				o->have_mask = 1;
			}
			break;
		case 3:
			if (olen >= 4) {
				o->gateway = *(const u32 *)(opts + i + 2);
				o->have_gateway = 1;
			}
			break;
		case 6:
			if (olen >= 4) {
				o->dns = *(const u32 *)(opts + i + 2);
				o->have_dns = 1;
			}
			break;
		case 51:
			if (olen == 4) {
				o->lease_seconds =
					net_ntohl(*(const u32 *)(opts + i + 2));
				o->have_lease = 1;
			}
			break;
		case 58:
			if (olen == 4)
				o->renew_seconds =
					net_ntohl(*(const u32 *)(opts + i + 2));
			break;
		case 59:
			if (olen == 4)
				o->rebind_seconds =
					net_ntohl(*(const u32 *)(opts + i + 2));
			break;
		case 54:
			if (olen == 4) {
				o->server = *(const u32 *)(opts + i + 2);
				o->have_server = 1;
			}
			break;
		default:
			break;
		}

		i += 2 + olen;
	}
}

int dhcp_parse(const u8 *frame, u32 len, u8 *msg_type,
	       struct dhcp_offer *o)
{
	const struct eth_hdr *eth;
	const u8 *ip;
	const u8 *udp;
	const u8 *dhcp;
	u32 dhcp_len;
	u32 opts_len;
	const u8 *opts;

	if (len < DHCP_OFF + 240)
		return -1;

	eth = (const struct eth_hdr *)frame;
	if (net_ntohs(eth->type) != ETH_TYPE_IP)
		return -1;

	ip = frame + ETH_HDR_LEN;
	if (ip[9] != IP_PROTO_UDP || *(const u16 *)(ip + 6) & 0x3fff)
		return -1;

	udp = ip + 20;
	if (net_ntohs(*(const u16 *)udp) != 67 ||
	    net_ntohs(*(const u16 *)(udp + 2)) != 68)
		return -1;

	dhcp = udp + 8;
	dhcp_len = net_ntohs(*(const u16 *)(udp + 4)) - 8;
	if (dhcp_len < 240 || dhcp_len > len - DHCP_OFF)
		return -1;
	if (dhcp[0] != 2 || *(const u32 *)(dhcp + 4) != dhcp_xid())
		return -1;

	opts = dhcp_options(dhcp, dhcp_len, &opts_len);
	if (!opts)
		return -1;

	/* The DHCP message type is the first option in our replies. */
	{
		u32 i = 0;

		*msg_type = 0;
		while (i < opts_len && opts[i] != 255) {
			u8 code = opts[i];
			u8 olen;

			if (code == 0) {
				i++;
				continue;
			}
			if (i + 1 >= opts_len)
				break;
			olen = opts[i + 1];
			if (i + 2 + olen > opts_len)
				break;
			if (code == 53 && olen == 1)
				*msg_type = opts[i + 2];
			i += 2 + olen;
		}
	}

	o->ip = *(const u32 *)(dhcp + 16);
	o->have_ip = o->ip != 0;
	dhcp_parse_options(opts, opts_len, o);
	return 0;
}
