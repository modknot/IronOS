/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_NET_FIREWALL_H
#define _IRONOS_NET_FIREWALL_H

#include <kernel/firewall.h>
#include <kernel/net.h>
#include <kernel/types.h>

struct net_fw_packet {
	u8 family;
	u8 proto;
	u8 outbound;
	u8 has_l4;
	u8 has_ports;
	u8 tcp_flags;
	u8 icmp_type;
	u8 state;
	u16 sport;
	u16 dport;
	u16 payload_len;
	u16 reserved;
	u32 tcp_seq;
	u32 tcp_ack;
	u32 bytes;
	u8 src[16];
	u8 dst[16];
};

int net_fw_parse_frame(const void *frame, u32 len, int outbound,
		       struct net_fw_packet *pkt);
void net_fw_format_addr(u8 family, const u8 addr[16], u8 prefix, char *buf,
			size_t size);

void net_fw_conn_init(void);
int net_fw_conn_validate(const struct net_fw_packet *pkt);
void net_fw_conn_expire(void);
int net_fw_conn_lookup(const struct net_fw_packet *pkt);
void net_fw_conn_create(const struct net_fw_packet *pkt);
int net_fw_conn_get_count(void);
int net_fw_conn_format(char *out, size_t outlen);

#endif /* _IRONOS_NET_FIREWALL_H */
