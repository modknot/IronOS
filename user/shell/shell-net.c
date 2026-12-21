/* SPDX-License-Identifier: GPL-2.0 */
#include <ironos/io/io.h>
#include <ironos/io/net.h>
#include <ironos/io/print.h>
#include <ironos/io/string.h>
#include <ironos/io/types.h>

#include "shell.h"

static void net_cmd_print(unsigned int cmd, const char *arg)
{
	char out[2048];
	long r;

	out[0] = '\0';
	r = io_net_cmd(cmd, arg, out, sizeof(out) - 1);
	if (r < 0) {
		io_print("net: command failed (%ld)\n", r);
		return;
	}
	out[sizeof(out) - 1] = '\0';
	if (out[0])
		io_print("%s", out);
}

void cmd_net(void)
{
	net_print_info();
}

void cmd_route(int argc, char **argv)
{
	(void)argc;
	(void)argv;
	net_cmd_print(IO_NET_ROUTE, "");
}

void cmd_ping(int argc, char **argv)
{
	char arg[64];
	u32 ip;
	u32 count = 4;

	if (argc < 2) {
		io_print("usage: ping <ip> [count]\n");
		return;
	}
	if (net_parse_ip(argv[1], &ip) < 0) {
		io_print("ping: bad address %s\n", argv[1]);
		return;
	}
	if (argc > 2 && shell_parse_uint(argv[2], &count) < 0) {
		io_print("ping: bad count %s\n", argv[2]);
		return;
	}
	snprintf(arg, sizeof(arg), "%s %u", argv[1], (unsigned int)count);
	(void)io_net_cmd(IO_NET_PING, arg, NULL, 0);
}

void cmd_ping6(int argc, char **argv)
{
	u8 addr[16];
	char shown[48];
	u32 count = 4;

	if (argc < 2) {
		io_print("usage: ping6 <ipv6-address> [count]\n");
		return;
	}
	if (net_ipv6_parse(argv[1], addr) < 0) {
		io_print("ping6: bad address %s\n", argv[1]);
		return;
	}
	if (argc > 2 && shell_parse_uint(argv[2], &count) < 0) {
		io_print("ping6: bad count %s\n", argv[2]);
		return;
	}
	net_ipv6_format(addr, shown, sizeof(shown));
	net_ipv6_ping(addr, count);
	io_print("ping6 %s: done\n", shown);
}

void cmd_udp(int argc, char **argv)
{
	char arg[320];
	char text[240];

	if (argc < 4) {
		io_print("usage: udp <ip> <port> <text>\n");
		return;
	}
	(void)shell_join_args(argc, argv, 3, text, sizeof(text));
	snprintf(arg, sizeof(arg), "%s %s %s", argv[1], argv[2], text);
	net_cmd_print(IO_NET_UDP, arg);
}

void cmd_dhcp(int argc, char **argv)
{
	if (argc < 2) {
		io_print("usage: dhcp configure|renew|release\n");
		return;
	}
	net_cmd_print(IO_NET_DHCP, argv[1]);
}

void cmd_tcp(int argc, char **argv)
{
	char arg[320];
	char text[240];

	if (argc < 4) {
		io_print("usage: tcp <ip> <port> <text>\n");
		return;
	}
	(void)shell_join_args(argc, argv, 3, text, sizeof(text));
	snprintf(arg, sizeof(arg), "%s %s %s", argv[1], argv[2], text);
	net_cmd_print(IO_NET_TCP, arg);
}

void cmd_tcpstream(int argc, char **argv)
{
	char arg[96];

	if (argc < 4) {
		io_print("usage: tcpstream <ip> <port> <bytes>\n");
		return;
	}
	snprintf(arg, sizeof(arg), "%s %s %s", argv[1], argv[2], argv[3]);
	net_cmd_print(IO_NET_TCPSTREAM, arg);
}

void cmd_dns6(int argc, char **argv)
{
	u8 addr[16];
	char buf[64];

	if (argc < 2) {
		io_print("usage: dns6 <name>\n");
		return;
	}
	if (io_net_dns6(argv[1], addr) < 0) {
		io_print("dns6: lookup failed\n");
		return;
	}
	net_ipv6_format(addr, buf, sizeof(buf));
	io_print("dns6: %s -> %s\n", argv[1], buf);
}

void cmd_dns(int argc, char **argv)
{
	if (argc < 2) {
		io_print("usage: dns <host>\n");
		return;
	}
	net_cmd_print(IO_NET_DNS, argv[1]);
}

void cmd_fw(int argc, char **argv)
{
	char arg[400];
	int used = 0;
	int i;

	for (i = 1; i < argc; i++) {
		int n = (int)strlen(argv[i]);

		if (used + n + 2 >= (int)sizeof(arg))
			break;
		if (i > 1)
			arg[used++] = ' ';
		memcpy(arg + used, argv[i], (size_t)n);
		used += n;
	}
	arg[used] = '\0';
	net_cmd_print(IO_NET_FW, arg);
}

void cmd_ntp(int argc, char **argv)
{
	char arg[64];
	char out[256];

	if (argc < 2) {
		io_print("usage: ntp <server-ip> [port]\n");
		return;
	}
	if (argc > 2)
		snprintf(arg, sizeof(arg), "%s %s", argv[1], argv[2]);
	else
		snprintf(arg, sizeof(arg), "%s", argv[1]);
	out[0] = '\0';
	if (io_net_cmd(IO_NET_NTP, arg, out, sizeof(out) - 1) < 0) {
		io_print("ntp: sync failed\n");
		return;
	}
	if (out[0])
		io_print("%s", out);
}
