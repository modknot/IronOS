/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Stateless first-match packet filter applied to IPv4 and IPv6 frames at
 * the Ethernet boundary.  Rules are evaluated in insertion order and the
 * implicit default is accept.
 */

#include <kernel/firewall.h>
#include <kernel/net.h>
#include <kernel/printk.h>
#include <kernel/string.h>
#include <kernel/types.h>

#define FW_MAX_RULES 32

static struct net_fw_rule fw_rules[FW_MAX_RULES];
static int fw_count;
static u64 fw_dropped;

void net_fw_init(void)
{
	memset(fw_rules, 0, sizeof(fw_rules));
	fw_count = 0;
	fw_dropped = 0;
}

u64 net_fw_dropped(void)
{
	return fw_dropped;
}

int net_fw_add(int action, int proto, u32 src_ip, u32 src_mask, int family,
	       u16 dst_port)
{
	struct net_fw_rule *rule;

	if (fw_count >= FW_MAX_RULES)
		return -1;
	rule = &fw_rules[fw_count++];
	rule->action = (u8)action;
	rule->proto = (u8)proto;
	rule->family = (u8)family;
	rule->valid = 1;
	rule->src_ip = src_ip;
	rule->src_mask = src_mask;
	rule->dst_port = dst_port;
	rule->dst_port_mask = dst_port ? 0xffff : 0;
	return 0;
}

void net_fw_clear(void)
{
	memset(fw_rules, 0, sizeof(fw_rules));
	fw_count = 0;
}

int net_fw_delete(int index)
{
	int i;

	if (index < 1 || index > fw_count)
		return -1;
	for (i = index - 1; i + 1 < fw_count; i++)
		fw_rules[i] = fw_rules[i + 1];
	fw_count--;
	memset(&fw_rules[fw_count], 0, sizeof(fw_rules[fw_count]));
	return 0;
}

int net_fw_format(char *out, size_t outlen)
{
	size_t used;
	int i;

	if (!out || !outlen)
		return 0;
	out[0] = '\0';
	snprintf(out, outlen, "firewall: %d rules, %llu dropped\n", fw_count,
		 (unsigned long long)fw_dropped);
	used = strlen(out);
	for (i = 0; i < fw_count && used + 1 < outlen; i++) {
		struct net_fw_rule *r = &fw_rules[i];
		char ip[24] = "any";
		char proto[12] = "any";
		char port[12] = "any";
		char family[8] = "any";

		if (r->proto == NET_FW_PROTO_ICMP)
			memcpy(proto, "icmp", 5);
		else if (r->proto == NET_FW_PROTO_ICMPV6)
			memcpy(proto, "icmpv6", 7);
		else if (r->proto == NET_FW_PROTO_TCP)
			memcpy(proto, "tcp", 4);
		else if (r->proto == NET_FW_PROTO_UDP)
			memcpy(proto, "udp", 4);
		if (r->family == 4)
			memcpy(family, "ipv4", 5);
		else if (r->family == 6)
			memcpy(family, "ipv6", 5);
		if (r->family == 4 && r->src_mask != 0)
			net_format_ip(r->src_ip, ip, sizeof(ip));
		if (r->dst_port_mask)
			snprintf(port, sizeof(port), "%u",
				 (unsigned int)r->dst_port);
		snprintf(out + used, outlen - used,
			 "  %d: %s proto %s family %s src %s port %s\n",
			 i + 1, r->action == NET_FW_DENY ? "deny" : "allow",
			 proto, family, ip, port);
		used = strlen(out);
	}
	return (int)used;
}

static int match_port(const struct net_fw_rule *r, const u8 *l4, u32 l4len,
		      int proto)
{
	u16 port;

	if (!r->dst_port_mask)
		return 1;
	if ((proto != NET_FW_PROTO_TCP && proto != NET_FW_PROTO_UDP) ||
	    l4len < 4)
		return 0;
	if (proto == NET_FW_PROTO_TCP && l4len < 20)
		return 0;
	port = (u16)((u16)l4[2] << 8 | l4[3]);
	return port == r->dst_port;
}

int net_fw_filter_frame(const void *frame, u32 len, int outbound)
{
	const u8 *p = frame;
	u16 type;
	int family;
	u8 proto;
	u32 src = 0;
	const u8 *l4;
	u32 l4len;
	int i;

	(void)outbound;
	if (len < ETH_HDR_LEN || fw_count == 0)
		return 1;
	type = (u16)((u16)p[12] << 8 | p[13]);
	if (type == 0x0800) {
		u32 ihl;

		if (len < ETH_HDR_LEN + 20)
			return 1;
		ihl = (u32)(p[14] & 0x0f) * 4;
		if (ihl < 20 || len < ETH_HDR_LEN + ihl)
			return 1;
		family = 4;
		proto = p[14 + 9];
		memcpy(&src, p + 14 + 12, 4);
		l4 = p + 14 + ihl;
		l4len = len - ETH_HDR_LEN - ihl;
	} else if (type == 0x86dd) {
		if (len < ETH_HDR_LEN + 40)
			return 1;
		family = 6;
		proto = p[14 + 6];
		l4 = p + 14 + 40;
		l4len = len - ETH_HDR_LEN - 40;
	} else {
		return 1;
	}
	for (i = 0; i < fw_count; i++) {
		const struct net_fw_rule *r = &fw_rules[i];

		if (r->family && r->family != family)
			continue;
		if (r->proto && r->proto != proto)
			continue;
		if (family == 4 && r->src_mask &&
		    (src & r->src_mask) != (r->src_ip & r->src_mask))
			continue;
		if (family == 6 && r->src_mask)
			continue;
		if (!match_port(r, l4, l4len, proto))
			continue;
		if (r->action == NET_FW_DENY) {
			fw_dropped++;
			return 0;
		}
		return 1;
	}
	return 1;
}
