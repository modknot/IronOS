/* SPDX-License-Identifier: GPL-2.0 */
#include <stdio.h>
#include <string.h>

#include <kernel/audit.h>
#include <kernel/firewall.h>
#include <kernel/net.h>

static u64 fake_now = 1000;
static int audit_calls;
static char audit_detail[AUDIT_DETAIL_MAX];

u64 get_jiffies(void)
{
	return fake_now;
}

unsigned long irq_save_flags(void)
{
	return 0;
}

void irq_restore_flags(unsigned long flags)
{
	(void)flags;
}

void audit_log(u8 type, u32 uid, u32 pid, int result, const char *detail)
{
	(void)type;
	(void)uid;
	(void)pid;
	(void)result;
	audit_calls++;
	strncpy(audit_detail, detail ? detail : "", sizeof(audit_detail) - 1);
	audit_detail[sizeof(audit_detail) - 1] = '\0';
}

void net_format_ip(u32 ip, char *buf, u32 size)
{
	snprintf(buf, size, "%u.%u.%u.%u", (unsigned)(ip & 0xff),
		 (unsigned)((ip >> 8) & 0xff), (unsigned)((ip >> 16) & 0xff),
		 (unsigned)((ip >> 24) & 0xff));
}

int net_ipv6_format(const u8 addr[16], char *buf, u32 size)
{
	static const char hex[] = "0123456789abcdef";
	int pos = 0;

	for (int i = 0; i < 8; i++) {
		u16 word = (u16)((u16)addr[i * 2] << 8 | addr[i * 2 + 1]);

		if (i && (int)size > pos + 1)
			buf[pos++] = ':';
		for (int s = 12; s >= 0 && (int)size > pos + 1; s -= 4)
			buf[pos++] = hex[(word >> s) & 0xf];
	}
	if (size)
		buf[pos < (int)size ? pos : (int)size - 1] = '\0';
	return pos;
}

static int failures;
static int checks;

static void check(int cond, const char *msg)
{
	checks++;
	if (!cond) {
		failures++;
		printf("FAIL: %s\n", msg);
	}
}

static void put16(u8 *p, u16 v)
{
	p[0] = (u8)(v >> 8);
	p[1] = (u8)(v & 0xff);
}

static void put32(u8 *p, u32 v)
{
	p[0] = (u8)(v >> 24);
	p[1] = (u8)(v >> 16);
	p[2] = (u8)(v >> 8);
	p[3] = (u8)v;
}

static void set_addr4(u8 out[16], u8 a, u8 b, u8 c, u8 d)
{
	memset(out, 0, 16);
	out[0] = a;
	out[1] = b;
	out[2] = c;
	out[3] = d;
}

static u32 make_ipv4(u8 *f, u8 proto, const u8 src[16], const u8 dst[16],
		     const u8 *l4, u32 l4len)
{
	u32 total = 20 + l4len;

	memset(f, 0, 14 + total);
	memset(f, 0xaa, 12);
	f[12] = 0x08;
	f[13] = 0x00;
	f[14] = 0x45;
	put16(f + 14 + 2, (u16)total);
	f[14 + 8] = 64;
	f[14 + 9] = proto;
	memcpy(f + 14 + 12, src, 4);
	memcpy(f + 14 + 16, dst, 4);
	if (l4len)
		memcpy(f + 14 + 20, l4, l4len);
	return 14 + total;
}

static u32 make_tcp4(u8 *f, const u8 src[16], const u8 dst[16], u16 sport,
		     u16 dport, u8 flags)
{
	u8 tcp[20];

	memset(tcp, 0, sizeof(tcp));
	put16(tcp, sport);
	put16(tcp + 2, dport);
	put32(tcp + 4, 1);
	put32(tcp + 8, 0);
	tcp[12] = 0x50;
	tcp[13] = flags;
	put16(tcp + 14, 4096);
	return make_ipv4(f, IP_PROTO_TCP, src, dst, tcp, 20);
}

static u32 make_udp4(u8 *f, const u8 src[16], const u8 dst[16], u16 sport,
		     u16 dport, const u8 *payload, u32 plen)
{
	u8 udp[64];

	memset(udp, 0, sizeof(udp));
	put16(udp, sport);
	put16(udp + 2, dport);
	put16(udp + 4, (u16)(8 + plen));
	if (plen)
		memcpy(udp + 8, payload, plen);
	return make_ipv4(f, IP_PROTO_UDP, src, dst, udp, 8 + plen);
}

static u32 make_icmp4(u8 *f, const u8 src[16], const u8 dst[16], u8 type,
		      u16 id, u16 seq)
{
	u8 icmp[8];

	memset(icmp, 0, sizeof(icmp));
	icmp[0] = type;
	put16(icmp + 4, id);
	put16(icmp + 6, seq);
	return make_ipv4(f, IP_PROTO_ICMP, src, dst, icmp, sizeof(icmp));
}

static u32 make_ipv6_udp(u8 *f, const u8 src[16], const u8 dst[16], u16 sport,
			 u16 dport, const u8 *payload, u32 plen)
{
	u32 total = 40 + 8 + plen;

	memset(f, 0, 14 + total);
	memset(f, 0xbb, 12);
	f[12] = 0x86;
	f[13] = 0xdd;
	f[14] = 0x60;
	put16(f + 14 + 4, (u16)(8 + plen));
	f[14 + 6] = IP_PROTO_UDP;
	f[14 + 7] = 64;
	memcpy(f + 14 + 8, src, 16);
	memcpy(f + 14 + 24, dst, 16);
	put16(f + 54, sport);
	put16(f + 56, dport);
	put16(f + 58, (u16)(8 + plen));
	if (plen)
		memcpy(f + 62, payload, plen);
	return 14 + total;
}

static void init_rule(struct net_fw_rule *r, int action, int dir, int proto,
		      int state)
{
	memset(r, 0, sizeof(*r));
	r->action = (u8)action;
	r->direction = (u8)dir;
	r->proto = (u8)proto;
	r->family = 4;
	r->state = (u8)state;
}

static void rule_add_dst4(struct net_fw_rule *r, u8 a, u8 b, u8 c, u8 d,
			  u16 port)
{
	u32 ip = net_ip4(a, b, c, d);

	memcpy(r->dst, &ip, 4);
	r->dst_set = 1;
	r->dst_prefix = 32;
	r->dst_port_set = 1;
	r->dst_port_min = port;
	r->dst_port_max = port;
}

int main(void)
{
	u8 frame[128];
	u8 s1[16], s2[16], s3[16], d1[16], d2[16];
	struct net_fw_rule r;
	char out[2048];
	u32 len;

	set_addr4(s1, 10, 0, 2, 15);
	set_addr4(s2, 10, 0, 2, 2);
	set_addr4(s3, 8, 8, 8, 8);
	set_addr4(d1, 192, 168, 1, 10);
	set_addr4(d2, 192, 168, 1, 11);

	net_fw_init();
	check(net_fw_conn_count() == 0, "init conn count");
	check(net_fw_filter_frame(frame, make_tcp4(frame, s1, s3, 1234, 80,
						    TCP_SYN), 1) == 1,
	      "default allow with no rules");
	net_fw_clear();
	net_fw_init();

	/* Preserve legacy fw add field layout and rule count text. */
	memset(&r, 0, sizeof(r));
	r.action = NET_FW_DENY;
	r.proto = NET_FW_PROTO_ICMP;
	check(net_fw_add_rule(&r) == 0, "add legacy icmp rule");
	net_fw_format(out, sizeof(out));
	check(strstr(out, "1 rules") != NULL, "format contains rule count");
	check(strstr(out, "deny proto icmp") != NULL, "format legacy wording");
	check(strstr(out, "in=allow out=allow") != NULL, "format policies");
	net_fw_clear();
	net_fw_format(out, sizeof(out));
	check(strstr(out, "0 rules") != NULL, "clear resets rules");

	/* Stateful outbound TCP with explicit established return rule. */
	net_fw_set_policy(NET_FW_DIR_IN, NET_FW_POLICY_DENY);
	init_rule(&r, NET_FW_ALLOW, NET_FW_DIR_OUT, NET_FW_PROTO_TCP,
		  NET_FW_STATE_NEW);
	rule_add_dst4(&r, 10, 0, 2, 2, 8020);
	check(net_fw_add_rule(&r) == 0, "add tcp new out rule");
	len = make_tcp4(frame, s1, s2, 40000, 8020, TCP_SYN);
	check(net_fw_filter_frame(frame, len, 1) == 1, "outbound syn allowed");
	check(net_fw_conn_count() == 1, "syn creates conntrack entry");
	check(net_fw_dropped() == 0 && net_fw_allowed() == 1, "syn counters");
	len = make_tcp4(frame, s2, s1, 8020, 40000, TCP_SYN | TCP_ACK);
	check(net_fw_filter_frame(frame, len, 0) == 0,
	      "inbound syn-ack drops under default deny");
	check(net_fw_dropped() == 1, "drop counter increments");

	init_rule(&r, NET_FW_ALLOW, NET_FW_DIR_IN, NET_FW_PROTO_TCP,
		  NET_FW_STATE_ESTABLISHED);
	check(net_fw_add_rule(&r) == 0, "add inbound established rule");
	check(net_fw_filter_frame(frame, len, 0) == 1,
	      "inbound syn-ack matches established rule");
	len = make_tcp4(frame, s1, s2, 40000, 8020, TCP_ACK);
	check(net_fw_filter_frame(frame, len, 1) == 1,
	      "outbound ack allowed by default outbound policy");

	init_rule(&r, NET_FW_DENY, NET_FW_DIR_OUT, NET_FW_PROTO_TCP,
		  NET_FW_STATE_ESTABLISHED);
	rule_add_dst4(&r, 10, 0, 2, 2, 8020);
	check(net_fw_add_rule(&r) == 0, "add established deny rule");
	check(net_fw_filter_frame(frame, len, 1) == 0,
	      "deny rule shadows established outbound packet");
	check(net_fw_delete(3) == 0, "delete deny rule");
	check(net_fw_filter_frame(frame, len, 1) == 1,
	      "established outbound resumes after delete");
	net_fw_format(out, sizeof(out));
	check(strstr(out, "state established") != NULL, "format state field");
	check(strstr(out, "pkts=") != NULL, "format rule counters");
	net_fw_conn_format(out, sizeof(out));
	check(strstr(out, "connections: 1") != NULL, "format conntrack count");
	check(strstr(out, "tcp") != NULL, "format conntrack proto");

	/* Invalid ACK without a connection never matches state new. */
	net_fw_clear();
	net_fw_set_policy(NET_FW_DIR_IN, NET_FW_POLICY_DENY);
	net_fw_set_policy(NET_FW_DIR_OUT, NET_FW_POLICY_DENY);
	init_rule(&r, NET_FW_ALLOW, NET_FW_DIR_OUT, NET_FW_PROTO_TCP,
		  NET_FW_STATE_NEW);
	rule_add_dst4(&r, 10, 0, 2, 2, 8020);
	net_fw_add_rule(&r);
	len = make_tcp4(frame, s1, s2, 40000, 8020, TCP_ACK);
	check(net_fw_filter_frame(frame, len, 1) == 0,
	      "stray TCP ACK is invalid and dropped");
	check(net_fw_conn_count() == 0, "invalid packet creates no conn");
	check(net_fw_allowed() == 0 && net_fw_dropped() == 1,
	      "invalid packet counters");

	/* TCP flag matching: require SYN and reject ACK. */
	net_fw_clear();
	init_rule(&r, NET_FW_ALLOW, NET_FW_DIR_OUT, NET_FW_PROTO_TCP,
		  NET_FW_STATE_ANY);
	rule_add_dst4(&r, 10, 0, 2, 2, 443);
	r.tcp_flags_mask = TCP_SYN | TCP_ACK;
	r.tcp_flags_value = TCP_SYN;
	net_fw_add_rule(&r);
	len = make_tcp4(frame, s1, s2, 40000, 443, TCP_SYN);
	check(net_fw_filter_frame(frame, len, 1) == 1, "SYN passes flags rule");
	net_fw_set_policy(NET_FW_DIR_OUT, NET_FW_POLICY_DENY);
	len = make_tcp4(frame, s1, s2, 40000, 443, TCP_SYN | TCP_ACK);
	check(net_fw_filter_frame(frame, len, 1) == 0,
	      "SYN+ACK rejected by !ack flags rule");

	/* UDP source port range and conntrack timeout. */
	net_fw_clear();
	net_fw_set_policy(NET_FW_DIR_OUT, NET_FW_POLICY_ALLOW);
	init_rule(&r, NET_FW_ALLOW, NET_FW_DIR_OUT, NET_FW_PROTO_UDP,
		  NET_FW_STATE_NEW);
	rule_add_dst4(&r, 8, 8, 8, 8, 53);
	r.src_port_set = 1;
	r.src_port_min = 40000;
	r.src_port_max = 40010;
	r.family = 4;
	net_fw_add_rule(&r);
	len = make_udp4(frame, s1, s3, 40005, 53, (const u8 *)"hi", 2);
	check(net_fw_filter_frame(frame, len, 1) == 1, "UDP port range accepts");
	check(net_fw_conn_count() == 1, "UDP new creates conntrack");
	net_fw_set_policy(NET_FW_DIR_OUT, NET_FW_POLICY_DENY);
	len = make_udp4(frame, s1, s3, 40011, 53, (const u8 *)"hi", 2);
	check(net_fw_filter_frame(frame, len, 1) == 0, "UDP port range rejects");
	fake_now += 61000;
	check(net_fw_conn_count() == 0, "UDP conntrack expires after timeout");

	/* IPv6 UDP prefix match and reverse established flow. */
	fake_now = 5000;
	net_fw_clear();
	net_fw_set_policy(NET_FW_DIR_IN, NET_FW_POLICY_DENY);
	net_fw_set_policy(NET_FW_DIR_OUT, NET_FW_POLICY_DENY);
	init_rule(&r, NET_FW_ALLOW, NET_FW_DIR_OUT, NET_FW_PROTO_UDP,
		  NET_FW_STATE_NEW);
	r.family = 6;
	r.src[0] = 0xfe;
	r.src[1] = 0x80;
	r.src_set = 1;
	r.src_prefix = 10;
	r.dst[0] = 0x20;
	r.dst[1] = 0x01;
	r.dst[2] = 0x0d;
	r.dst[3] = 0xb8;
	r.dst_set = 1;
	r.dst_prefix = 32;
	r.dst_port_set = 1;
	r.dst_port_min = 53;
	r.dst_port_max = 53;
	net_fw_add_rule(&r);
	memset(s1, 0, 16);
	s1[0] = 0xfe;
	s1[1] = 0x80;
	s1[15] = 1;
	memset(d1, 0, 16);
	d1[0] = 0x20;
	d1[1] = 0x01;
	d1[2] = 0x0d;
	d1[3] = 0xb8;
	d1[15] = 1;
	len = make_ipv6_udp(frame, s1, d1, 5555, 53, (const u8 *)"q", 1);
	check(net_fw_filter_frame(frame, len, 1) == 1, "IPv6 prefix rule accepts");
	memset(s2, 0, 16);
	s2[0] = 0xfe;
	s2[1] = 0xc0;
	s2[15] = 1;
	len = make_ipv6_udp(frame, s2, d1, 5555, 53, (const u8 *)"q", 1);
	check(net_fw_filter_frame(frame, len, 1) == 0, "IPv6 /10 rejects fec0::");
	init_rule(&r, NET_FW_ALLOW, NET_FW_DIR_IN, NET_FW_PROTO_UDP,
		  NET_FW_STATE_ESTABLISHED);
	r.family = 6;
	net_fw_add_rule(&r);
	len = make_ipv6_udp(frame, d1, s1, 53, 5555, (const u8 *)"a", 1);
	check(net_fw_filter_frame(frame, len, 0) == 1,
	      "IPv6 reply matches conntrack established");

	/* ICMP echo request/reply state. */
	set_addr4(s2, 10, 0, 2, 2);
	net_fw_clear();
	net_fw_set_policy(NET_FW_DIR_IN, NET_FW_POLICY_DENY);
	net_fw_set_policy(NET_FW_DIR_OUT, NET_FW_POLICY_DENY);
	init_rule(&r, NET_FW_ALLOW, NET_FW_DIR_OUT, NET_FW_PROTO_ICMP,
		  NET_FW_STATE_NEW);
	rule_add_dst4(&r, 10, 0, 2, 2, 0);
	r.dst_port_set = 0;
	net_fw_add_rule(&r);
	init_rule(&r, NET_FW_ALLOW, NET_FW_DIR_IN, NET_FW_PROTO_ICMP,
		  NET_FW_STATE_ESTABLISHED);
	net_fw_add_rule(&r);
	len = make_icmp4(frame, s1, s2, 8, 0x1234, 1);
	check(net_fw_filter_frame(frame, len, 1) == 1, "ICMP echo request");
	len = make_icmp4(frame, s2, s1, 0, 0x1234, 1);
	check(net_fw_filter_frame(frame, len, 0) == 1, "ICMP echo reply state");
	len = make_icmp4(frame, s2, s1, 0, 0x9999, 1);
	check(net_fw_filter_frame(frame, len, 0) == 0,
	      "ICMP unrelated reply rejected");

	/* Deny logging writes an audit event. */
	net_fw_clear();
	net_fw_set_log(1);
	audit_calls = 0;
	len = make_tcp4(frame, s1, s2, 40000, 22, TCP_SYN);
	check(net_fw_filter_frame(frame, len, 1) == 0, "policy deny drops");
	check(audit_calls == 1, "policy deny logs via audit");
	check(strstr(audit_detail, "fw deny") != NULL, "audit detail prefix");
	net_fw_set_log(0);
	len = make_tcp4(frame, s1, s2, 40000, 22, TCP_SYN);
	net_fw_filter_frame(frame, len, 1);
	check(audit_calls == 1, "logging off stops audit");

	/* Non-IP frames pass; malformed IP frames drop. */
	len = 14;
	memset(frame, 0, len);
	frame[12] = 0x08;
	frame[13] = 0x06;
	check(net_fw_filter_frame(frame, len, 0) == 1, "ARP frame passes");
	frame[12] = 0x08;
	frame[13] = 0x00;
	check(net_fw_filter_frame(frame, len, 0) == 0, "truncated IP drops");

	printf("firewall_test: %s (%d checks, %d failures)\n",
	       failures ? "FAIL" : "PASS", checks, failures);
	return failures ? 1 : 0;
}
