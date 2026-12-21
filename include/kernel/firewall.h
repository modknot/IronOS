/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_FIREWALL_H
#define _IRONOS_FIREWALL_H

#include <kernel/types.h>

#define NET_FW_MAX_RULES 64
#define NET_FW_MAX_CONNS 128

#define NET_FW_ALLOW 0
#define NET_FW_DENY 1
#define NET_FW_POLICY_ALLOW 0
#define NET_FW_POLICY_DENY 1

#define NET_FW_DIR_ANY 0
#define NET_FW_DIR_IN 1
#define NET_FW_DIR_OUT 2

#define NET_FW_PROTO_ANY 0
#define NET_FW_PROTO_ICMP 1
#define NET_FW_PROTO_TCP 6
#define NET_FW_PROTO_UDP 17
#define NET_FW_PROTO_ICMPV6 58

#define NET_FW_STATE_ANY 0
#define NET_FW_STATE_NEW 1
#define NET_FW_STATE_ESTABLISHED 2
#define NET_FW_STATE_INVALID 3

struct net_fw_rule {
	u8 action;
	u8 direction;
	u8 proto;
	u8 family;		/* 0 any, 4 IPv4, 6 IPv6 */
	u8 state;
	u8 log;
	u8 src_set;
	u8 dst_set;
	u8 src_prefix;
	u8 dst_prefix;
	u8 tcp_flags_mask;
	u8 tcp_flags_value;
	u8 icmp_type_set;
	u8 icmp_type;
	u8 src_port_set;
	u8 dst_port_set;
	u16 src_port_min;
	u16 src_port_max;
	u16 dst_port_min;
	u16 dst_port_max;
	u8 src[16];
	u8 dst[16];
	u64 packets;
	u64 bytes;
};

int net_fw_add_rule(const struct net_fw_rule *rule);
void net_fw_clear(void);
int net_fw_delete(int index);
void net_fw_set_policy(int direction, int policy);
int net_fw_get_policy(int direction);
void net_fw_set_log(int enabled);
int net_fw_get_log(void);
int net_fw_format(char *out, size_t outlen);
int net_fw_conn_format(char *out, size_t outlen);
int net_fw_conn_count(void);
int net_fw_filter_frame(const void *frame, u32 len, int outbound);
void net_fw_init(void);
u64 net_fw_dropped(void);
u64 net_fw_allowed(void);
int net_fw_export(struct net_fw_rule *rules, int max, u8 *policy_in,
		  u8 *policy_out, u8 *log);
int net_fw_import(const struct net_fw_rule *rules, int count, u8 policy_in,
		  u8 policy_out, u8 log);

#endif /* _IRONOS_FIREWALL_H */
