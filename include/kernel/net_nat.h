/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_NET_NAT_H
#define _IRONOS_NET_NAT_H

#include <kernel/types.h>

#define NET_NAT_MAX_FORWARDS 32
#define NET_NAT_MAX_CONNS 128
#define NET_NAT_MAX_RULES NET_NAT_MAX_FORWARDS

struct net_nat_forward {
	u8 proto;
	u16 ext_port;
	u32 internal_ip;
	u16 internal_port;
	u64 packets;
	u64 bytes;
};

void net_nat_init(void);
int net_nat_add(u8 proto, u16 ext_port, u32 internal_ip, u16 internal_port);
int net_nat_delete(int index);
void net_nat_clear(void);
int net_nat_count(void);
int net_nat_enabled(void);
int net_nat_export(struct net_nat_forward *out, int max);
int net_nat_import(const struct net_nat_forward *in, int count);
int net_nat_format(char *out, size_t outlen);
int net_nat_pre_rx(u8 *frame, u32 len);
int net_nat_post_tx(u8 *frame, u32 len);

#endif /* _IRONOS_NET_NAT_H */
