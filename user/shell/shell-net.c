/* SPDX-License-Identifier: GPL-2.0 */
#include <ironos/syscall.h>
#include <kernel/net.h>
#include <kernel/printk.h>
#include <kernel/string.h>
#include <kernel/types.h>

#include "shell.h"

static void net_cmd_print(unsigned int cmd, const char *arg)
{
	char out[600];
	long r;

	out[0] = '\0';
	r = ironos_net_cmd(cmd, arg, out, sizeof(out) - 1);
	if (r < 0) {
		printk("net: command failed (%ld)\n", r);
		return;
	}
	out[sizeof(out) - 1] = '\0';
	if (out[0])
		printk("%s", out);
}

void cmd_net(void)
{
	net_print_info();
}

void cmd_route(int argc, char **argv)
{
	(void)argc;
	(void)argv;
	net_cmd_print(IRONOS_NETCMD_ROUTE, "");
}

void cmd_ping(int argc, char **argv)
{
	char arg[64];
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
	snprintf(arg, sizeof(arg), "%s %u", argv[1], (unsigned int)count);
	(void)ironos_net_cmd(IRONOS_NETCMD_PING, arg, NULL, 0);
}

void cmd_ping6(int argc, char **argv)
{
	u8 addr[16];
	char shown[48];
	u32 count = 4;

	if (argc < 2) {
		printk("usage: ping6 <ipv6-address> [count]\n");
		return;
	}
	if (net_ipv6_parse(argv[1], addr) < 0) {
		printk("ping6: bad address %s\n", argv[1]);
		return;
	}
	if (argc > 2 && shell_parse_uint(argv[2], &count) < 0) {
		printk("ping6: bad count %s\n", argv[2]);
		return;
	}
	net_ipv6_format(addr, shown, sizeof(shown));
	net_ipv6_ping(addr, count);
	printk("ping6 %s: done\n", shown);
}

void cmd_udp(int argc, char **argv)
{
	char arg[320];
	char text[240];

	if (argc < 4) {
		printk("usage: udp <ip> <port> <text>\n");
		return;
	}
	(void)shell_join_args(argc, argv, 3, text, sizeof(text));
	snprintf(arg, sizeof(arg), "%s %s %s", argv[1], argv[2], text);
	net_cmd_print(IRONOS_NETCMD_UDP, arg);
}

void cmd_dhcp(int argc, char **argv)
{
	if (argc < 2) {
		printk("usage: dhcp configure|renew|release\n");
		return;
	}
	net_cmd_print(IRONOS_NETCMD_DHCP, argv[1]);
}

void cmd_tcp(int argc, char **argv)
{
	char arg[320];
	char text[240];

	if (argc < 4) {
		printk("usage: tcp <ip> <port> <text>\n");
		return;
	}
	(void)shell_join_args(argc, argv, 3, text, sizeof(text));
	snprintf(arg, sizeof(arg), "%s %s %s", argv[1], argv[2], text);
	net_cmd_print(IRONOS_NETCMD_TCP, arg);
}

void cmd_dns(int argc, char **argv)
{
	if (argc < 2) {
		printk("usage: dns <host>\n");
		return;
	}
	net_cmd_print(IRONOS_NETCMD_DNS, argv[1]);
}
