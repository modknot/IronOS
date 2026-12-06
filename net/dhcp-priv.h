/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_DHCP_PRIV_H
#define _IRONOS_DHCP_PRIV_H

#include <kernel/net.h>
#include <kernel/types.h>

#define DHCP_OFF	(ETH_HDR_LEN + 20 + 8)
#define DHCP_XID	0x49524f53	/* "IROS" */

#define DHCP_DISCOVER	1
#define DHCP_OFFER	2
#define DHCP_REQUEST	3
#define DHCP_RELEASE	7
#define DHCP_ACK	5

struct dhcp_offer {
	u32 ip;
	u32 mask;
	u32 gateway;
	u32 dns;
	u32 server;
	u32 lease_seconds;
	u32 renew_seconds;
	u32 rebind_seconds;
	int have_ip;
	int have_mask;
	int have_gateway;
	int have_dns;
	int have_server;
	int have_lease;
};

int dhcp_send(u8 type, u32 requested_ip, u32 server_ip, int use_lease_source);
int dhcp_parse(const u8 *frame, u32 len, u8 *msg_type,
	       struct dhcp_offer *o);

#endif /* _IRONOS_DHCP_PRIV_H */
