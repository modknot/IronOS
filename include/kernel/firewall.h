/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_FIREWALL_H
#define _IRONOS_FIREWALL_H

#include <kernel/types.h>

#define NET_FW_ALLOW 0
#define NET_FW_DENY 1
#define NET_FW_PROTO_ANY 0
#define NET_FW_PROTO_ICMP 1
#define NET_FW_PROTO_TCP 6
#define NET_FW_PROTO_UDP 17
#define NET_FW_PROTO_ICMPV6 58

struct net_fw_rule {
	u8 action;
	u8 proto;
	u8 family;	/* 0 any, 4 IPv4, 6 IPv6 */
	u8 valid;
	u32 src_ip;
	u32 src_mask;
	u16 dst_port;	/* 0 any */
	u16 dst_port_mask;
};

int net_fw_filter_frame(const void *frame, u32 len, int outbound);
int net_fw_add(int action, int proto, u32 src_ip, u32 src_mask, int family,
	       u16 dst_port);
void net_fw_clear(void);
int net_fw_delete(int index);
int net_fw_format(char *out, size_t outlen);
void net_fw_init(void);
u64 net_fw_dropped(void);

#endif /* _IRONOS_FIREWALL_H */
