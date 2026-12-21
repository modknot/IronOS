/* SPDX-License-Identifier: GPL-2.0 */
#include <kernel/printk.h>
#include <kernel/net_svc.h>
#include <kernel/errno.h>
#include <kernel/firewall.h>
#include <kernel/fs.h>
#include <kernel/net.h>
#include <kernel/rtc.h>
#include <kernel/net_nat.h>
#include <kernel/net_svc.h>
#include <kernel/sched.h>
#include <kernel/string.h>

static int split_tokens(const char *arg, char *copy, size_t size,
			char **argv, int max)
{
	int argc = 0;
	size_t n;

	if (!arg)
		arg = "";
	n = strlen(arg);
	if (n + 1 > size)
		return -ENAMETOOLONG;
	memcpy(copy, arg, n + 1);
	while (*copy && argc < max) {
		char *start;

		while (*copy == ' ' || *copy == '\t')
			*copy++ = '\0';
		if (!*copy)
			break;
		start = copy;
		while (*copy && *copy != ' ' && *copy != '\t')
			copy++;
		argv[argc++] = start;
	}
	return argc;
}

static int parse_u32(const char *text, u32 *out)
{
	u32 value = 0;

	if (!text || !*text)
		return -1;
	while (*text) {
		if (*text < '0' || *text > '9')
			return -1;
		value = value * 10 + (u32)(*text++ - '0');
	}
	*out = value;
	return 0;
}

static const char *join_from(char **argv, int argc, int start, char *out,
			     size_t size)
{
	size_t len = 0;
	int i;

	out[0] = '\0';
	for (i = start; i < argc; i++) {
		size_t n = strlen(argv[i]);

		if (len + n + 2 >= size)
			break;
		if (i > start)
			out[len++] = ' ';
		memcpy(out + len, argv[i], n);
		len += n;
		out[len] = '\0';
	}
	return out;
}


static int parse_fw_proto(const char *text, u8 *proto)
{
	if (!strcmp(text, "any"))
		*proto = NET_FW_PROTO_ANY;
	else if (!strcmp(text, "tcp"))
		*proto = NET_FW_PROTO_TCP;
	else if (!strcmp(text, "udp"))
		*proto = NET_FW_PROTO_UDP;
	else if (!strcmp(text, "icmp"))
		*proto = NET_FW_PROTO_ICMP;
	else if (!strcmp(text, "icmpv6"))
		*proto = NET_FW_PROTO_ICMPV6;
	else
		return -1;
	return 0;
}

static int parse_fw_dir(const char *text, u8 *dir)
{
	if (!strcmp(text, "any"))
		*dir = NET_FW_DIR_ANY;
	else if (!strcmp(text, "in"))
		*dir = NET_FW_DIR_IN;
	else if (!strcmp(text, "out"))
		*dir = NET_FW_DIR_OUT;
	else
		return -1;
	return 0;
}

static int parse_fw_state(const char *text, u8 *state)
{
	if (!strcmp(text, "any"))
		*state = NET_FW_STATE_ANY;
	else if (!strcmp(text, "new"))
		*state = NET_FW_STATE_NEW;
	else if (!strcmp(text, "established"))
		*state = NET_FW_STATE_ESTABLISHED;
	else if (!strcmp(text, "invalid"))
		*state = NET_FW_STATE_INVALID;
	else
		return -1;
	return 0;
}

static int parse_fw_family(const char *text, u8 *family)
{
	if (!strcmp(text, "any"))
		*family = 0;
	else if (!strcmp(text, "ipv4"))
		*family = 4;
	else if (!strcmp(text, "ipv6"))
		*family = 6;
	else
		return -1;
	return 0;
}

static int parse_fw_policy(const char *text, int *policy)
{
	if (!strcmp(text, "allow"))
		*policy = NET_FW_POLICY_ALLOW;
	else if (!strcmp(text, "deny"))
		*policy = NET_FW_POLICY_DENY;
	else
		return -1;
	return 0;
}

static int fw_parse_addr(const char *text, u8 addr[16], u8 *prefix, u8 *set,
			 u8 *family)
{
	char ip_text[64];
	const char *slash;
	u32 pfx;
	size_t n;

	if (!strcmp(text, "any")) {
		memset(addr, 0, 16);
		*prefix = 0;
		*set = 0;
		*family = 0;
		return 0;
	}
	slash = strchr(text, '/');
	n = slash ? (size_t)(slash - text) : strlen(text);
	if (!n || n >= sizeof(ip_text))
		return -1;
	memcpy(ip_text, text, n);
	ip_text[n] = '\0';
	memset(addr, 0, 16);
	if (strchr(ip_text, ':')) {
		if (net_ipv6_parse(ip_text, addr) < 0)
			return -1;
		pfx = 128;
		if (slash && (parse_u32(slash + 1, &pfx) < 0 || pfx > 128))
			return -1;
		*prefix = (u8)pfx;
		*set = 1;
		*family = 6;
		return 0;
	}
	{
		u32 v4;
		u32 limit = 32;

		if (net_parse_ip(ip_text, &v4) < 0)
			return -1;
		pfx = limit;
		if (slash && (parse_u32(slash + 1, &pfx) < 0 || pfx > limit))
			return -1;
		memcpy(addr, &v4, 4);
		*prefix = (u8)pfx;
		*set = 1;
		*family = 4;
		return 0;
	}
}

static int fw_parse_port(const char *text, u8 *set, u16 *min, u16 *max)
{
	const char *dash;
	char part[16];
	size_t n;
	u32 lo, hi;

	if (!strcmp(text, "any")) {
		*set = 0;
		*min = 0;
		*max = 0;
		return 0;
	}
	dash = strchr(text, '-');
	n = dash ? (size_t)(dash - text) : strlen(text);
	if (!n || n >= sizeof(part))
		return -1;
	memcpy(part, text, n);
	part[n] = '\0';
	if (parse_u32(part, &lo) < 0 || lo > 65535)
		return -1;
	if (dash) {
		if (parse_u32(dash + 1, &hi) < 0 || hi > 65535)
			return -1;
	} else {
		hi = lo;
	}
	if (lo > hi)
		return -1;
	*set = 1;
	*min = (u16)lo;
	*max = (u16)hi;
	return 0;
}

static int strncasecmp_local(const char *text, size_t n, const char *word)
{
	size_t i;

	if (strlen(word) != n)
		return 1;
	for (i = 0; i < n; i++) {
		char a = text[i];

		if (a >= 'A' && a <= 'Z')
			a = (char)(a - 'A' + 'a');
		if (a != word[i])
			return 1;
	}
	return 0;
}

static int fw_flag_bit(const char *name, size_t n, u8 *bit)
{
	if (n == 3 && !strncasecmp_local(name, n, "syn"))
		*bit = TCP_SYN;
	else if (n == 3 && !strncasecmp_local(name, n, "ack"))
		*bit = TCP_ACK;
	else if (n == 3 && !strncasecmp_local(name, n, "fin"))
		*bit = TCP_FIN;
	else if (n == 3 && !strncasecmp_local(name, n, "rst"))
		*bit = TCP_RST;
	else if (n == 3 && !strncasecmp_local(name, n, "psh"))
		*bit = TCP_PSH;
	else if (n == 3 && !strncasecmp_local(name, n, "urg"))
		*bit = 0x20;
	else
		return -1;
	return 0;
}

static int fw_parse_flags(const char *text, u8 *mask, u8 *value)
{
	const char *p = text;

	if (!p || !*p)
		return -1;
	while (*p) {
		const char *start;
		size_t n;
		u8 bit;
		int neg = 0;

		if (*p == '!') {
			neg = 1;
			p++;
		}
		start = p;
		while (*p && *p != ',')
			p++;
		n = (size_t)(p - start);
		if (fw_flag_bit(start, n, &bit) < 0)
			return -1;
		*mask |= bit;
		if (!neg)
			*value |= bit;
		if (*p == ',') {
			p++;
			if (!*p)
				return -1;
		}
	}
	return 0;
}

static int fw_parse_rule(int argc, char **argv, struct net_fw_rule *rule)
{
	int legacy;
	int opt;
	int i;
	u8 sfamily, dfamily;
	const char *src;
	const char *dst;
	const char *sport;
	const char *dport;

	if (argc < 5)
		return -EINVAL;
	memset(rule, 0, sizeof(*rule));
	if (!strcmp(argv[1], "deny"))
		rule->action = NET_FW_DENY;
	else if (!strcmp(argv[1], "allow"))
		rule->action = NET_FW_ALLOW;
	else
		return -EINVAL;
	legacy = parse_fw_proto(argv[2], &rule->proto) == 0;
	if (legacy) {
		src = argv[3];
		sport = "any";
		dst = "any";
		dport = argv[4];
		opt = 5;
		rule->direction = NET_FW_DIR_ANY;
	} else {
		if (argc < 8)
			return -EINVAL;
		if (parse_fw_dir(argv[2], &rule->direction) < 0 ||
		    parse_fw_proto(argv[3], &rule->proto) < 0)
			return -EINVAL;
		src = argv[4];
		sport = argv[5];
		dst = argv[6];
		dport = argv[7];
		opt = 8;
	}
	if (fw_parse_addr(src, rule->src, &rule->src_prefix, &rule->src_set,
			  &sfamily) < 0 ||
	    fw_parse_addr(dst, rule->dst, &rule->dst_prefix, &rule->dst_set,
			  &dfamily) < 0)
		return -EINVAL;
	if (rule->src_set && rule->dst_set && sfamily != dfamily)
		return -EINVAL;
	rule->family = rule->src_set ? sfamily : (rule->dst_set ? dfamily : 0);
	if (fw_parse_port(sport, &rule->src_port_set, &rule->src_port_min,
			  &rule->src_port_max) < 0 ||
	    fw_parse_port(dport, &rule->dst_port_set, &rule->dst_port_min,
			  &rule->dst_port_max) < 0)
		return -EINVAL;
	for (i = opt; i < argc;) {
		if (!strcmp(argv[i], "state")) {
			if (i + 1 >= argc ||
			    parse_fw_state(argv[i + 1], &rule->state) < 0)
				return -EINVAL;
			i += 2;
		} else if (!strcmp(argv[i], "flags") ||
			   !strcmp(argv[i], "tcpflags")) {
			if (i + 1 >= argc ||
			    (rule->proto != NET_FW_PROTO_TCP &&
			     rule->proto != NET_FW_PROTO_ANY) ||
			    fw_parse_flags(argv[i + 1], &rule->tcp_flags_mask,
					   &rule->tcp_flags_value) < 0)
				return -EINVAL;
			i += 2;
		} else if (!strcmp(argv[i], "icmp-type") ||
			   !strcmp(argv[i], "icmptype")) {
			u32 type;

			if (i + 1 >= argc || parse_u32(argv[i + 1], &type) < 0 ||
			    type > 255)
				return -EINVAL;
			rule->icmp_type_set = 1;
			rule->icmp_type = (u8)type;
			i += 2;
		} else if (!strcmp(argv[i], "family")) {
			u8 family = 0;

			if (i + 1 >= argc ||
			    parse_fw_family(argv[i + 1], &family) < 0)
				return -EINVAL;
			if (family && rule->family && family != rule->family)
				return -EINVAL;
			if (family)
				rule->family = family;
			i += 2;
		} else if (!strcmp(argv[i], "log")) {
			rule->log = 1;
			i++;
		} else {
			return -EINVAL;
		}
	}
	return 0;
}

#define FW_CONFIG_PATH "/iron/cfg/ironos-fw.bin"
#define FW_CONFIG_MAGIC "IFWCFG01"
#define FW_CONFIG_VERSION 1

struct fw_config_image {
	char magic[8];
	u32 version;
	u32 count;
	u8 policy_in;
	u8 policy_out;
	u8 log;
	u8 reserved[5];
	struct net_fw_rule rules[NET_FW_MAX_RULES];
};

static struct fw_config_image fw_image;

int net_fw_save(void)
{
	struct inode *dir;
	struct inode *inode;
	int count;

	dir = vfs_lookup_path("/iron/cfg", ramfs_root());
	if (!dir) {
		int ret = vfs_mkdir(ramfs_root(), "/iron/cfg");

		if (ret < 0 && ret != -EEXIST)
			return ret;
		dir = vfs_lookup_path("/iron/cfg", ramfs_root());
		if (!dir)
			return -ENOENT;
	}
	memset(&fw_image, 0, sizeof(fw_image));
	memcpy(fw_image.magic, FW_CONFIG_MAGIC, 8);
	fw_image.version = FW_CONFIG_VERSION;
	count = net_fw_export(fw_image.rules, NET_FW_MAX_RULES,
			      &fw_image.policy_in, &fw_image.policy_out,
			      &fw_image.log);
	if (count < 0)
		return count;
	fw_image.count = (u32)count;
	inode = vfs_lookup_path(FW_CONFIG_PATH, ramfs_root());
	if (!inode)
		inode = vfs_create_file(ramfs_root(), FW_CONFIG_PATH);
	if (!inode)
		return -EIO;
	if (vfs_truncate(inode, 0) < 0)
		return -EIO;
	if (vfs_write(inode, &fw_image, sizeof(fw_image), 0) !=
	    (ssize_t)sizeof(fw_image))
		return -EIO;
	(void)vfs_fsync(inode);
	return 0;
}

int net_fw_load(void)
{
	struct inode *inode = vfs_lookup_path(FW_CONFIG_PATH, ramfs_root());

	if (!inode || !S_ISREG(inode->mode))
		return -ENOENT;
	if (inode->size != sizeof(fw_image))
		return -EINVAL;
	if (vfs_read(inode, &fw_image, sizeof(fw_image), 0) !=
	    (ssize_t)sizeof(fw_image))
		return -EIO;
	if (memcmp(fw_image.magic, FW_CONFIG_MAGIC, 8) ||
	    fw_image.version != FW_CONFIG_VERSION ||
	    fw_image.count > NET_FW_MAX_RULES)
		return -EINVAL;
	return net_fw_import(fw_image.rules, (int)fw_image.count,
			     fw_image.policy_in, fw_image.policy_out,
			     fw_image.log);
}

#define NAT_CONFIG_PATH "/iron/cfg/ironos-nat.bin"
#define NAT_CONFIG_MAGIC "INATCFG1"
#define NAT_CONFIG_VERSION 1

struct nat_config_image {
	char magic[8];
	u32 version;
	u32 count;
	struct net_nat_forward rules[NET_NAT_MAX_FORWARDS];
};

static struct nat_config_image nat_image;

int net_nat_save(void)
{
	struct inode *dir;
	struct inode *inode;
	int count;

	dir = vfs_lookup_path("/iron/cfg", ramfs_root());
	if (!dir) {
		int ret = vfs_mkdir(ramfs_root(), "/iron/cfg");

		if (ret < 0 && ret != -EEXIST)
			return ret;
		dir = vfs_lookup_path("/iron/cfg", ramfs_root());
		if (!dir)
			return -ENOENT;
	}
	memset(&nat_image, 0, sizeof(nat_image));
	memcpy(nat_image.magic, NAT_CONFIG_MAGIC, 8);
	nat_image.version = NAT_CONFIG_VERSION;
	count = net_nat_export(nat_image.rules, NET_NAT_MAX_FORWARDS);
	if (count < 0)
		return count;
	nat_image.count = (u32)count;
	inode = vfs_lookup_path(NAT_CONFIG_PATH, ramfs_root());
	if (!inode)
		inode = vfs_create_file(ramfs_root(), NAT_CONFIG_PATH);
	if (!inode)
		return -EIO;
	if (vfs_truncate(inode, 0) < 0)
		return -EIO;
	if (vfs_write(inode, &nat_image, sizeof(nat_image), 0) !=
	    (ssize_t)sizeof(nat_image))
		return -EIO;
	(void)vfs_fsync(inode);
	return 0;
}

int net_nat_load(void)
{
	struct inode *inode = vfs_lookup_path(NAT_CONFIG_PATH, ramfs_root());

	if (!inode || !S_ISREG(inode->mode))
		return -ENOENT;
	if (inode->size != sizeof(nat_image))
		return -EINVAL;
	if (vfs_read(inode, &nat_image, sizeof(nat_image), 0) !=
	    (ssize_t)sizeof(nat_image))
		return -EIO;
	if (memcmp(nat_image.magic, NAT_CONFIG_MAGIC, 8) ||
	    nat_image.version != NAT_CONFIG_VERSION ||
	    nat_image.count > NET_NAT_MAX_FORWARDS)
		return -EINVAL;
	return net_nat_import(nat_image.rules, (int)nat_image.count);
}

static int nat_dispatch(int argc, char **argv, char *out, size_t outlen)
{
	if (argc < 1 || !strcmp(argv[0], "list")) {
		if (out && outlen)
			net_nat_format(out, outlen);
		return 0;
	}
	if (!strcmp(argv[0], "add")) {
		u8 proto;
		u32 ext, ip, internal;
		int ret;

		if (argc < 5)
			return -EINVAL;
		if (!strcmp(argv[1], "tcp"))
			proto = IP_PROTO_TCP;
		else if (!strcmp(argv[1], "udp"))
			proto = IP_PROTO_UDP;
		else
			return -EINVAL;
		if (parse_u32(argv[2], &ext) < 0 || !ext || ext > 65535 ||
		    net_parse_ip(argv[3], &ip) < 0 ||
		    parse_u32(argv[4], &internal) < 0 || !internal ||
		    internal > 65535)
			return -EINVAL;
		ret = net_nat_add(proto, (u16)ext, ip, (u16)internal);
		if (ret < 0)
			return ret;
		(void)net_nat_save();
		if (out && outlen)
			net_nat_format(out, outlen);
		return 0;
	}
	if (!strcmp(argv[0], "del")) {
		u32 index;

		if (argc < 2 || parse_u32(argv[1], &index) < 0 ||
		    net_nat_delete((int)index) < 0)
			return -EINVAL;
		(void)net_nat_save();
		if (out && outlen)
			net_nat_format(out, outlen);
		return 0;
	}
	if (!strcmp(argv[0], "save")) {
		int ret = net_nat_save();

		if (out && outlen)
			snprintf(out, outlen, "nat: %s\n",
				 ret < 0 ? "save failed" : "saved");
		return ret < 0 ? ret : 0;
	}
	if (!strcmp(argv[0], "load")) {
		int ret = net_nat_load();

		if (ret < 0)
			return ret;
		if (out && outlen)
			net_nat_format(out, outlen);
		return 0;
	}
	if (!strcmp(argv[0], "clear")) {
		net_nat_clear();
		(void)net_nat_save();
		if (out && outlen)
			net_nat_format(out, outlen);
		return 0;
	}
	return -EINVAL;
}

static int fw_dispatch(int argc, char **argv, char *out, size_t outlen)
{
	if (argc < 1)
		return -EINVAL;
	if (!strcmp(argv[0], "nat"))
		return nat_dispatch(argc - 1, argv + 1, out, outlen);
	if (!strcmp(argv[0], "list")) {
		if (out && outlen)
			net_fw_format(out, outlen);
		return 0;
	}
	if (!strcmp(argv[0], "conn")) {
		if (out && outlen)
			net_fw_conn_format(out, outlen);
		return 0;
	}
	if (!strcmp(argv[0], "save")) {
		int ret = net_fw_save();

		if (out && outlen)
			snprintf(out, outlen, "firewall: %s\n",
				 ret < 0 ? "save failed" : "saved");
		return ret < 0 ? ret : 0;
	}
	if (!strcmp(argv[0], "load")) {
		int ret = net_fw_load();

		if (ret < 0) {
			if (out && outlen)
				snprintf(out, outlen,
					 "firewall: no saved configuration (%d)\n",
					 ret);
			return ret;
		}
		if (out && outlen)
			net_fw_format(out, outlen);
		return 0;
	}
	if (!strcmp(argv[0], "clear")) {
		net_fw_clear();
		if (out && outlen)
			net_fw_format(out, outlen);
		return 0;
	}
	if (!strcmp(argv[0], "del")) {
		u32 index;

		if (argc < 2 || parse_u32(argv[1], &index) < 0 ||
		    net_fw_delete((int)index) < 0)
			return -EINVAL;
		if (out && outlen)
			net_fw_format(out, outlen);
		return 0;
	}
	if (!strcmp(argv[0], "policy")) {
		if (argc >= 2) {
			u8 dir;
			int policy;

			if (argc < 3 || parse_fw_dir(argv[1], &dir) < 0 ||
			    dir == NET_FW_DIR_ANY ||
			    parse_fw_policy(argv[2], &policy) < 0)
				return -EINVAL;
			net_fw_set_policy(dir, policy);
		}
		if (out && outlen)
			snprintf(out, outlen, "policy: in=%s out=%s log=%s\n",
				 net_fw_get_policy(NET_FW_DIR_IN) ==
				 NET_FW_POLICY_DENY ? "deny" : "allow",
				 net_fw_get_policy(NET_FW_DIR_OUT) ==
				 NET_FW_POLICY_DENY ? "deny" : "allow",
				 net_fw_get_log() ? "on" : "off");
		return 0;
	}
	if (!strcmp(argv[0], "log")) {
		if (argc < 2)
			return -EINVAL;
		if (!strcmp(argv[1], "on"))
			net_fw_set_log(1);
		else if (!strcmp(argv[1], "off"))
			net_fw_set_log(0);
		else
			return -EINVAL;
		if (out && outlen)
			snprintf(out, outlen, "firewall log: %s\n",
				 net_fw_get_log() ? "on" : "off");
		return 0;
	}
	if (!strcmp(argv[0], "add")) {
		struct net_fw_rule rule;
		int ret = fw_parse_rule(argc, argv, &rule);

		if (ret < 0)
			return ret;
		if (net_fw_add_rule(&rule) < 0)
			return -ENOSPC;
		if (out && outlen)
			net_fw_format(out, outlen);
		return 0;
	}
	return -EINVAL;
}

int netcmd_dispatch(const char *cmd, const char *arg, char *out, size_t outlen)
{
	char copy[512];
	char *argv[16];
	int argc;
	u32 ip, port, count;

	if (!cmd)
		return -EINVAL;
	argc = split_tokens(arg, copy, sizeof(copy), argv, 16);
	if (argc < 0)
		return argc;

	if (!strcmp(cmd, "dhcp")) {
		if (argc < 1)
			return -EINVAL;
		if (!strcmp(argv[0], "configure"))
			return net_dhcp_configure();
		if (!strcmp(argv[0], "renew"))
			return net_dhcp_renew();
		if (!strcmp(argv[0], "release"))
			return net_dhcp_release();
		return -EINVAL;
	}
	if (!strcmp(cmd, "ping")) {
		if (argc < 1 || net_parse_ip(argv[0], &ip) < 0)
			return -EINVAL;
		count = 4;
		if (argc > 1 && parse_u32(argv[1], &count) < 0)
			return -EINVAL;
		return net_ping(ip, count);
	}
	if (!strcmp(cmd, "route")) {
		net_route_show();
		return 0;
	}
	if (!strcmp(cmd, "udp")) {
		char text[240];
		u8 reply[400];
		int rlen;
		u32 rip;
		u16 rport;
		char ipbuf[24];

		if (argc < 3 || net_parse_ip(argv[0], &ip) < 0 ||
		    parse_u32(argv[1], &port) < 0 || port > 65535)
			return -EINVAL;
		join_from(argv, argc, 2, text, sizeof(text));
		net_udp_flush();
		if (net_udp_send(ip, (u16)port, 40001, text, strlen(text)) < 0)
			return -EIO;
		rlen = net_udp_recv(&rip, &rport, reply,
				    sizeof(reply) - 1, 2000);
		if (rlen < 0)
			return -ETIMEDOUT;
		reply[rlen] = '\0';
		net_format_ip(rip, ipbuf, sizeof(ipbuf));
		if (out && outlen)
			snprintf(out, outlen,
				 "udp: %d bytes from %s:%u: %s\n", rlen,
				 ipbuf, (unsigned int)rport, (char *)reply);
		return 0;
	}
	if (!strcmp(cmd, "ntp")) {
		u8 req[48];
		u8 reply[48];
		u32 rip;
		u16 rport;
		int rlen;
		u64 secs;
		u64 unix_secs;

		if (argc < 1 || net_parse_ip(argv[0], &ip) < 0)
			return -EINVAL;
		port = 123;
		if (argc > 1 && (parse_u32(argv[1], &port) < 0 || !port ||
				 port > 65535))
			return -EINVAL;
		memset(req, 0, sizeof(req));
		req[0] = 0x1b;
		net_udp_flush();
		if (net_udp_send(ip, (u16)port, 40123, req, sizeof(req)) < 0)
			return -EIO;
		rlen = net_udp_recv(&rip, &rport, reply, sizeof(reply), 3000);
		if (rlen < 48)
			return -ETIMEDOUT;
		if ((reply[0] & 7) != 4 || reply[1] == 0)
			return -EINVAL;
		secs = 0;
		for (int i = 0; i < 8; i++)
			secs = (secs << 8) | reply[40 + (u32)i];
		if (secs < 2208988800ULL)
			return -EINVAL;
		unix_secs = secs - 2208988800ULL;
		if (rtc_set_unix(unix_secs) < 0)
			return -EIO;
		if (out && outlen)
			snprintf(out, outlen,
				 "ntp: synchronized RTC to unix %llu\n",
				 (unsigned long long)unix_secs);
		return 0;
	}
	if (!strcmp(cmd, "tcp")) {
		char text[240];
		u8 reply[600];
		int rlen;

		if (argc < 3 || net_parse_ip(argv[0], &ip) < 0 ||
		    parse_u32(argv[1], &port) < 0 || port > 65535)
			return -EINVAL;
		join_from(argv, argc, 2, text, sizeof(text));
		rlen = net_tcp_request(ip, (u16)port, text, strlen(text), reply,
				       sizeof(reply) - 1, 3000);
		if (rlen < 0)
			return -EIO;
		reply[rlen] = '\0';
		if (out && outlen)
			snprintf(out, outlen, "tcp: %d bytes received: %s\n",
				 rlen, (char *)reply);
		return 0;
	}
	if (!strcmp(cmd, "tcpstream")) {
		static u8 tx[60000];
		static u8 rx[60000];
		u32 total;
		u32 got = 0;
		int id;

		if (argc < 3 || net_parse_ip(argv[0], &ip) < 0 ||
		    parse_u32(argv[1], &port) < 0 || port > 65535 ||
		    parse_u32(argv[2], &total) < 0 || !total || total > 60000)
			return -EINVAL;
		for (u32 i = 0; i < total; i++)
			tx[i] = (u8)(i * 31 + 7);
		id = net_tcp_open(ip, (u16)port, 3000);
		if (id < 0)
			return -EIO;
		if (net_tcp_send(id, tx, total) < 0) {
			net_tcp_close(id);
			return -EIO;
		}
		while (got < total) {
			int n = net_tcp_recv(id, rx, total - got, 5000);

			if (n <= 0) {
				net_tcp_close(id);
				return -ETIMEDOUT;
			}
			for (int i = 0; i < n; i++) {
				if (rx[i] != tx[got + (u32)i]) {
					net_tcp_close(id);
					return -EIO;
				}
			}
			got += (u32)n;
		}
		net_tcp_close(id);
		if (out && outlen)
			snprintf(out, outlen, "tcpstream: %u bytes echoed\n",
				 total);
		return 0;
	}
	if (!strcmp(cmd, "dns")) {
		char ipbuf[24];

		if (argc < 1)
			return -EINVAL;
		if (net_dns_lookup(argv[0], &ip, 3000) < 0)
			return -ENOENT;
		net_format_ip(ip, ipbuf, sizeof(ipbuf));
		if (out && outlen)
			snprintf(out, outlen, "dns: %s -> %s\n", argv[0], ipbuf);
		return 0;
	}
	if (!strcmp(cmd, "fw"))
		return fw_dispatch(argc, argv, out, outlen);
	if (!strcmp(cmd, "dns6")) {
		char buf[64];
		u8 addr6[16];

		if (argc < 1)
			return -EINVAL;
		if (net_dns_lookup6(argv[0], addr6, 3000) < 0)
			return -ENOENT;
		net_ipv6_format(addr6, buf, sizeof(buf));
		if (out && outlen)
			snprintf(out, outlen, "dns6: %s -> %s\n", argv[0], buf);
		return 0;
	}
	return -EINVAL;
}