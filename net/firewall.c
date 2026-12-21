/* SPDX-License-Identifier: GPL-2.0 */
#include <kernel/audit.h>
#include <kernel/firewall.h>
#include <kernel/printk.h>
#include <kernel/spinlock.h>
#include <kernel/string.h>
#include <kernel/timer.h>
#include <kernel/types.h>
#include <kernel/errno.h>

#include "firewall.h"

extern unsigned long irq_save_flags(void);
extern void irq_restore_flags(unsigned long flags);

static struct net_fw_rule fw_rules[NET_FW_MAX_RULES];
static int fw_count;
static u8 fw_policy[2];
static u8 fw_log_enabled;
static u64 fw_dropped;
static u64 fw_allowed;
static spinlock_t fw_lock = SPINLOCK_INIT;

static void fw_lock_acquire(unsigned long *flags)
{
	*flags = irq_save_flags();
	spin_lock(&fw_lock);
}

static void fw_lock_release(unsigned long flags)
{
	spin_unlock(&fw_lock);
	irq_restore_flags(flags);
}

static const char *fw_action_name(u8 action)
{
	return action == NET_FW_DENY ? "deny" : "allow";
}

static const char *fw_dir_name(u8 dir)
{
	if (dir == NET_FW_DIR_IN)
		return "in";
	if (dir == NET_FW_DIR_OUT)
		return "out";
	return "any";
}

static const char *fw_proto_name(u8 proto)
{
	switch (proto) {
	case NET_FW_PROTO_ICMP:
		return "icmp";
	case NET_FW_PROTO_TCP:
		return "tcp";
	case NET_FW_PROTO_UDP:
		return "udp";
	case NET_FW_PROTO_ICMPV6:
		return "icmpv6";
	default:
		return "any";
	}
}

static const char *fw_state_name(u8 state)
{
	switch (state) {
	case NET_FW_STATE_NEW:
		return "new";
	case NET_FW_STATE_ESTABLISHED:
		return "established";
	case NET_FW_STATE_INVALID:
		return "invalid";
	default:
		return "any";
	}
}

static const char *fw_policy_name(u8 policy)
{
	return policy == NET_FW_POLICY_DENY ? "deny" : "allow";
}

static void fw_format_port(char *buf, size_t size, u8 set, u16 min, u16 max)
{
	if (!set)
		snprintf(buf, size, "any");
	else if (min == max)
		snprintf(buf, size, "%u", (unsigned int)min);
	else
		snprintf(buf, size, "%u-%u", (unsigned int)min,
			 (unsigned int)max);
}

static size_t fw_append(char *out, size_t outlen, size_t used,
			const char *fmt, ...)
{
	va_list ap;
	int n;

	if (used + 1 >= outlen)
		return outlen ? outlen - 1 : 0;
	va_start(ap, fmt);
	n = vsnprintf(out + used, outlen - used, fmt, ap);
	va_end(ap);
	if (n < 0)
		return used;
	if ((size_t)n >= outlen - used)
		return outlen - 1;
	return used + (size_t)n;
}

void net_fw_init(void)
{
	unsigned long flags;

	fw_lock_acquire(&flags);
	memset(fw_rules, 0, sizeof(fw_rules));
	fw_count = 0;
	fw_policy[0] = NET_FW_POLICY_ALLOW;
	fw_policy[1] = NET_FW_POLICY_ALLOW;
	fw_log_enabled = 0;
	fw_dropped = 0;
	fw_allowed = 0;
	net_fw_conn_init();
	fw_lock_release(flags);
}

u64 net_fw_dropped(void)
{
	return fw_dropped;
}

u64 net_fw_allowed(void)
{
	return fw_allowed;
}

int net_fw_conn_count(void)
{
	unsigned long flags;
	int n;

	fw_lock_acquire(&flags);
	n = net_fw_conn_get_count();
	fw_lock_release(flags);
	return n;
}

int net_fw_add_rule(const struct net_fw_rule *rule)
{
	unsigned long flags;
	struct net_fw_rule *dst;
	u8 max_prefix;

	if (!rule)
		return -1;
	if (rule->action > NET_FW_DENY || rule->direction > NET_FW_DIR_OUT ||
	    rule->state > NET_FW_STATE_INVALID)
		return -1;
	if (rule->proto != NET_FW_PROTO_ANY && rule->proto != NET_FW_PROTO_TCP &&
	    rule->proto != NET_FW_PROTO_UDP && rule->proto != NET_FW_PROTO_ICMP &&
	    rule->proto != NET_FW_PROTO_ICMPV6)
		return -1;
	if (rule->family != 0 && rule->family != 4 && rule->family != 6)
		return -1;
	max_prefix = rule->family == 6 ? 128 : 32;
	if (rule->src_set && rule->src_prefix > max_prefix)
		return -1;
	if (rule->dst_set && rule->dst_prefix > max_prefix)
		return -1;
	if (rule->src_port_set && rule->src_port_min > rule->src_port_max)
		return -1;
	if (rule->dst_port_set && rule->dst_port_min > rule->dst_port_max)
		return -1;
	if (rule->tcp_flags_mask && rule->proto != NET_FW_PROTO_TCP &&
	    rule->proto != NET_FW_PROTO_ANY)
		return -1;
	fw_lock_acquire(&flags);
	if (fw_count >= NET_FW_MAX_RULES) {
		fw_lock_release(flags);
		return -1;
	}
	dst = &fw_rules[fw_count++];
	*dst = *rule;
	dst->packets = 0;
	dst->bytes = 0;
	fw_lock_release(flags);
	return 0;
}

void net_fw_clear(void)
{
	unsigned long flags;

	fw_lock_acquire(&flags);
	memset(fw_rules, 0, sizeof(fw_rules));
	fw_count = 0;
	fw_dropped = 0;
	fw_allowed = 0;
	net_fw_conn_init();
	fw_lock_release(flags);
}

int net_fw_delete(int index)
{
	unsigned long flags;
	int i;

	if (index < 1 || index > NET_FW_MAX_RULES)
		return -1;
	fw_lock_acquire(&flags);
	if (index > fw_count) {
		fw_lock_release(flags);
		return -1;
	}
	for (i = index - 1; i + 1 < fw_count; i++)
		fw_rules[i] = fw_rules[i + 1];
	fw_count--;
	memset(&fw_rules[fw_count], 0, sizeof(fw_rules[fw_count]));
	fw_lock_release(flags);
	return 0;
}

void net_fw_set_policy(int direction, int policy)
{
	unsigned long flags;

	if (direction != NET_FW_DIR_IN && direction != NET_FW_DIR_OUT)
		return;
	fw_lock_acquire(&flags);
	fw_policy[direction - 1] = policy == NET_FW_POLICY_DENY ?
		NET_FW_POLICY_DENY : NET_FW_POLICY_ALLOW;
	fw_lock_release(flags);
}

int net_fw_get_policy(int direction)
{
	if (direction != NET_FW_DIR_IN && direction != NET_FW_DIR_OUT)
		return NET_FW_POLICY_ALLOW;
	return fw_policy[direction - 1];
}

void net_fw_set_log(int enabled)
{
	fw_log_enabled = enabled ? 1 : 0;
}

int net_fw_get_log(void)
{
	return fw_log_enabled;
}

static int fw_prefix_match(const u8 *addr, const u8 *rule_addr, u8 prefix)
{
	u32 full = prefix / 8;
	u32 rem = prefix % 8;
	u8 mask;

	if (full && memcmp(addr, rule_addr, full))
		return 0;
	if (rem) {
		mask = (u8)(0xffu << (8 - rem));
		if ((addr[full] & mask) != (rule_addr[full] & mask))
			return 0;
	}
	return 1;
}

static int fw_port_match(u16 port, u8 set, u16 min, u16 max)
{
	return !set || (port >= min && port <= max);
}

static int fw_rule_match(const struct net_fw_rule *r,
			 const struct net_fw_packet *pkt)
{
	u8 dir = pkt->outbound ? NET_FW_DIR_OUT : NET_FW_DIR_IN;

	if (r->direction && r->direction != dir)
		return 0;
	if (r->family && r->family != pkt->family)
		return 0;
	if (r->proto && r->proto != pkt->proto)
		return 0;
	if (r->state && r->state != pkt->state)
		return 0;
	if (r->tcp_flags_mask) {
		if (pkt->proto != NET_FW_PROTO_TCP || !pkt->has_l4)
			return 0;
		if ((pkt->tcp_flags & r->tcp_flags_mask) != r->tcp_flags_value)
			return 0;
	}
	if (r->icmp_type_set) {
		if (pkt->proto != NET_FW_PROTO_ICMP &&
		    pkt->proto != NET_FW_PROTO_ICMPV6)
			return 0;
		if (pkt->icmp_type != r->icmp_type)
			return 0;
	}
	if (r->src_set && !fw_prefix_match(pkt->src, r->src, r->src_prefix))
		return 0;
	if (r->dst_set && !fw_prefix_match(pkt->dst, r->dst, r->dst_prefix))
		return 0;
	if (r->src_port_set || r->dst_port_set) {
		if (pkt->proto != NET_FW_PROTO_TCP &&
		    pkt->proto != NET_FW_PROTO_UDP)
			return 0;
		if (!pkt->has_ports)
			return 0;
		if (!fw_port_match(pkt->sport, r->src_port_set,
				   r->src_port_min, r->src_port_max))
			return 0;
		if (!fw_port_match(pkt->dport, r->dst_port_set,
				   r->dst_port_min, r->dst_port_max))
			return 0;
	}
	return 1;
}

static int fw_packet_new(const struct net_fw_packet *pkt)
{
	if (!pkt->has_l4)
		return 0;
	if (pkt->proto == NET_FW_PROTO_TCP) {
		if (!pkt->has_ports)
			return 0;
		return (pkt->tcp_flags & (TCP_SYN | TCP_ACK)) == TCP_SYN;
	}
	if (pkt->proto == NET_FW_PROTO_ICMP) {
		if (pkt->icmp_type == 8)
			return 1;
		if (pkt->icmp_type == 0)
			return 0;
		return 1;
	}
	if (pkt->proto == NET_FW_PROTO_ICMPV6) {
		if (pkt->icmp_type == 128)
			return 1;
		if (pkt->icmp_type == 129)
			return 0;
		return 1;
	}
	return 1;
}

static void fw_log_deny(const struct net_fw_packet *pkt, int rule_index)
{
	char src[56], dst[56], detail[AUDIT_DETAIL_MAX];
	u8 prefix = pkt->family == 4 ? 32 : 128;

	net_fw_format_addr(pkt->family, pkt->src, prefix, src, sizeof(src));
	net_fw_format_addr(pkt->family, pkt->dst, prefix, dst, sizeof(dst));
	if (pkt->has_ports && (pkt->proto == NET_FW_PROTO_TCP ||
			       pkt->proto == NET_FW_PROTO_UDP))
		snprintf(detail, sizeof(detail), "fw deny #%d %s %s:%u -> %s:%u",
			 rule_index, fw_proto_name(pkt->proto), src,
			 (unsigned int)pkt->sport, dst,
			 (unsigned int)pkt->dport);
	else
		snprintf(detail, sizeof(detail), "fw deny #%d %s %s -> %s",
			 rule_index, fw_proto_name(pkt->proto), src, dst);
	audit_log(AUDIT_NET, 0, 0, -1, detail);
}

int net_fw_filter_frame(const void *frame, u32 len, int outbound)
{
	struct net_fw_packet pkt;
	unsigned long flags;
	int rc;
	int allow;
	int i;

	rc = net_fw_parse_frame(frame, len, outbound, &pkt);
	if (rc == 0)
		return 1;
	if (rc < 0) {
		fw_lock_acquire(&flags);
		fw_dropped++;
		fw_lock_release(flags);
		return 0;
	}
	pkt.outbound = outbound ? 1 : 0;
	fw_lock_acquire(&flags);
	if (pkt.has_l4 && pkt.proto == NET_FW_PROTO_TCP &&
	    !net_fw_conn_validate(&pkt)) {
		pkt.state = NET_FW_STATE_INVALID;
	} else if (pkt.has_l4 && net_fw_conn_lookup(&pkt)) {
		pkt.state = NET_FW_STATE_ESTABLISHED;
	} else if (fw_packet_new(&pkt)) {
		pkt.state = NET_FW_STATE_NEW;
	} else {
		pkt.state = NET_FW_STATE_INVALID;
	}

	for (i = 0; i < fw_count; i++) {
		struct net_fw_rule *r = &fw_rules[i];

		if (!fw_rule_match(r, &pkt))
			continue;
		r->packets++;
		r->bytes += pkt.bytes;
		allow = r->action != NET_FW_DENY;
		if (allow) {
			fw_allowed++;
			if (pkt.state == NET_FW_STATE_NEW && pkt.has_l4)
				net_fw_conn_create(&pkt);
			else if (pkt.state == NET_FW_STATE_INVALID)
				fw_dropped++;
		} else {
			fw_dropped++;
			if (r->log || fw_log_enabled)
				fw_log_deny(&pkt, i + 1);
		}
		fw_lock_release(flags);
		return allow;
	}
	allow = fw_policy[pkt.outbound ? NET_FW_DIR_OUT - 1 :
			  NET_FW_DIR_IN - 1] != NET_FW_POLICY_DENY;
	if (allow) {
		fw_allowed++;
		if (pkt.state == NET_FW_STATE_NEW && pkt.has_l4)
			net_fw_conn_create(&pkt);
	} else {
		fw_dropped++;
		if (fw_log_enabled)
			fw_log_deny(&pkt, 0);
	}
	fw_lock_release(flags);
	return allow;
}

int net_fw_format(char *out, size_t outlen)
{
	unsigned long flags;
	size_t used = 0;
	int i;

	if (!out || !outlen)
		return 0;
	out[0] = '\0';
	fw_lock_acquire(&flags);
	used = fw_append(out, outlen, used,
			 "firewall: in=%s out=%s, %d rules, %d conns, %llu dropped, %llu allowed\n",
			 fw_policy_name(fw_policy[0]),
			 fw_policy_name(fw_policy[1]), fw_count,
			 net_fw_conn_get_count(),
			 (unsigned long long)fw_dropped,
			 (unsigned long long)fw_allowed);
	for (i = 0; i < fw_count && used + 1 < outlen; i++) {
		struct net_fw_rule *r = &fw_rules[i];
		char src[56], dst[56], sport[16], dport[16];
		const char *family = r->family == 4 ? "ipv4" :
			(r->family == 6 ? "ipv6" : "any");

		if (r->src_set)
			net_fw_format_addr(r->family, r->src, r->src_prefix,
					   src, sizeof(src));
		else
			strcpy(src, "any");
		if (r->dst_set)
			net_fw_format_addr(r->family, r->dst, r->dst_prefix,
					   dst, sizeof(dst));
		else
			strcpy(dst, "any");
		fw_format_port(sport, sizeof(sport), r->src_port_set,
			       r->src_port_min, r->src_port_max);
		fw_format_port(dport, sizeof(dport), r->dst_port_set,
			       r->dst_port_min, r->dst_port_max);
		used = fw_append(out, outlen, used,
				 "  %d: %s proto %s family %s dir %s state %s src %s sport %s dst %s dport %s",
				 i + 1, fw_action_name(r->action),
				 fw_proto_name(r->proto), family,
				 fw_dir_name(r->direction),
				 fw_state_name(r->state), src, sport, dst, dport);
		if (r->tcp_flags_mask) {
			used = fw_append(out, outlen, used, " flags 0x%02x/0x%02x",
					 (unsigned int)r->tcp_flags_value,
					 (unsigned int)r->tcp_flags_mask);
		}
		if (r->icmp_type_set)
			used = fw_append(out, outlen, used, " icmp-type %u",
					 (unsigned int)r->icmp_type);
		if (r->log)
			used = fw_append(out, outlen, used, " log");
		used = fw_append(out, outlen, used, " pkts=%llu bytes=%llu\n",
				 (unsigned long long)r->packets,
				 (unsigned long long)r->bytes);
	}
	fw_lock_release(flags);
	return (int)used;
}

int net_fw_export(struct net_fw_rule *rules, int max, u8 *policy_in,
		  u8 *policy_out, u8 *log)
{
	unsigned long flags;
	int n;

	if (!rules || max < 0)
		return -EINVAL;
	fw_lock_acquire(&flags);
	n = fw_count < max ? fw_count : max;
	if (n)
		memcpy(rules, fw_rules, (size_t)n * sizeof(*rules));
	if (policy_in)
		*policy_in = fw_policy[0];
	if (policy_out)
		*policy_out = fw_policy[1];
	if (log)
		*log = fw_log_enabled;
	fw_lock_release(flags);
	return n;
}

int net_fw_import(const struct net_fw_rule *rules, int count, u8 policy_in,
		  u8 policy_out, u8 log)
{
	unsigned long flags;
	int i;

	if (!rules || count < 0 || count > NET_FW_MAX_RULES ||
	    policy_in > NET_FW_POLICY_DENY || policy_out > NET_FW_POLICY_DENY)
		return -EINVAL;
	for (i = 0; i < count; i++) {
		const struct net_fw_rule *r = &rules[i];

		if (r->action > NET_FW_DENY || r->direction > NET_FW_DIR_OUT ||
		    r->state > NET_FW_STATE_INVALID)
			return -EINVAL;
	}
	fw_lock_acquire(&flags);
	memset(fw_rules, 0, sizeof(fw_rules));
	fw_count = 0;
	fw_policy[0] = policy_in;
	fw_policy[1] = policy_out;
	fw_log_enabled = log ? 1 : 0;
	if (count)
		memcpy(fw_rules, rules, (size_t)count * sizeof(*rules));
	fw_count = count;
	net_fw_conn_init();
	fw_lock_release(flags);
	return 0;
}
