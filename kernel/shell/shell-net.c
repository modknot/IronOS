/* SPDX-License-Identifier: GPL-2.0 */
#include <kernel/net.h>
#include <kernel/printk.h>
#include <kernel/string.h>
#include <kernel/types.h>

#include "shell.h"

void cmd_net(void)
{
	net_print_info();
}

void cmd_route(int argc, char **argv)
{
	(void)argc;
	(void)argv;
	net_route_show();
}

void cmd_ping(int argc, char **argv)
{
	u32 ip;
	u32 count = 4;

	if (argc < 2) {
		printk("usage: ping <ip> [count]\n");
		return;
	}

	if (net_parse_ip(argv[1], &ip) < 0) {
		printk("ping: bad address %s\n", argv[1]);
		return;
	}

	if (argc > 2 && shell_parse_uint(argv[2], &count) < 0) {
		printk("ping: bad count %s\n", argv[2]);
		return;
	}

	net_ping(ip, count);
}

void cmd_ping6(int argc, char **argv)
{
	u8 addr[16];
	char shown[48];
	u32 count = 4;
	int replies;

	if (argc < 2) {
		printk("usage: ping6 <ipv6-address> [count]\n");
		return;
	}
	if (net_ipv6_parse(argv[1], addr) < 0) {
		printk("ping6: bad address %s\n", argv[1]);
		return;
	}
	if (argc > 2) {
		if (shell_parse_uint(argv[2], &count) < 0 || count == 0 ||
		    count > 16) {
			printk("ping6: bad count %s\n", argv[2]);
			return;
		}
	}
	replies = net_ipv6_ping(addr, count);
	net_ipv6_format(addr, shown, sizeof(shown));
	printk("ping6 %s: %d/%u replies\n", shown, replies, count);
}

void cmd_udp(int argc, char **argv)
{
	u32 ip;
	u32 port;
	char text[240];
	u8 reply[400];
	u32 rlen;
	u32 rip;
	u16 rport;
	char ipbuf[24];
	u32 len;

	if (argc < 4) {
		printk("usage: udp <ip> <port> <text>\n");
		return;
	}

	if (net_parse_ip(argv[1], &ip) < 0 ||
	    shell_parse_uint(argv[2], &port) < 0 || port > 65535) {
		printk("udp: bad address or port\n");
		return;
	}

	len = shell_join_args(argc, argv, 3, text, sizeof(text));

	net_udp_flush();
	if (net_udp_send(ip, (u16)port, 40001, text, len) < 0) {
		printk("udp: send failed\n");
		return;
	}

	rlen = (u32)net_udp_recv(&rip, &rport, reply, sizeof(reply) - 1, 2000);
	if ((int)rlen < 0) {
		printk("udp: no reply from %s:%u\n", argv[1], port);
		return;
	}

	reply[rlen] = '\0';
	net_format_ip(rip, ipbuf, sizeof(ipbuf));
	printk("udp: %u bytes from %s:%u: %s\n", rlen, ipbuf,
	       (unsigned int)rport, (char *)reply);
}

void cmd_dhcp(int argc, char **argv)
{
	if (argc < 2) {
		printk("usage: dhcp configure|renew|release\n");
		return;
	}

	if (!strcmp(argv[1], "configure")) {
		if (net_dhcp_configure() < 0)
			printk("dhcp: configuration failed\n");
		return;
	}

	if (!strcmp(argv[1], "renew")) {
		if (net_dhcp_renew() < 0)
			printk("dhcp: renew failed\n");
		return;
	}

	if (!strcmp(argv[1], "release")) {
		if (net_dhcp_release() < 0)
			printk("dhcp: release failed\n");
		return;
	}

	printk("usage: dhcp configure|renew|release\n");
}

void cmd_tcp(int argc, char **argv)
{
	u32 ip;
	u32 port;
	char text[240];
	u8 reply[600];
	int rlen;
	u32 len;

	if (argc < 4) {
		printk("usage: tcp <ip> <port> <text>\n");
		return;
	}

	if (net_parse_ip(argv[1], &ip) < 0 ||
	    shell_parse_uint(argv[2], &port) < 0 || port > 65535) {
		printk("tcp: bad address or port\n");
		return;
	}

	len = shell_join_args(argc, argv, 3, text, sizeof(text));

	printk("tcp: connecting to %s:%u\n", argv[1], port);
	rlen = net_tcp_request(ip, (u16)port, text, len, reply,
			       sizeof(reply) - 1, 3000);

	if (rlen < 0) {
		printk("tcp: connection failed or no response\n");
		return;
	}

	reply[rlen] = '\0';
	printk("tcp: %d bytes received: %s\n", rlen, (char *)reply);
}

void cmd_dns(int argc, char **argv)
{
	u32 ip;
	char ipbuf[24];

	if (argc < 2) {
		printk("usage: dns <name>\n");
		return;
	}

	printk("dns: resolving %s...\n", argv[1]);
	if (net_dns_lookup(argv[1], &ip, 3000) < 0) {
		printk("dns: lookup failed\n");
		return;
	}

	net_format_ip(ip, ipbuf, sizeof(ipbuf));
	printk("dns: %s -> %s\n", argv[1], ipbuf);
}
