/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_IO_NET_H
#define _IRONOS_IO_NET_H

#ifdef __cplusplus
extern "C" {
#endif

#include <ironos/io/types.h>

#define ETH_ALEN		6
#define ETH_HDR_LEN		14
#define NET_MTU			1500
#define NET_FRAME_MAX		1514

#define ETH_TYPE_IP		0x0800
#define ETH_TYPE_ARP		0x0806
#define ETH_TYPE_IPV6		0x86dd

#define IP_PROTO_ICMP		1
#define IP_PROTO_TCP		6
#define IP_PROTO_UDP		17

#define TCP_FIN			0x01
#define TCP_SYN			0x02
#define TCP_RST			0x04
#define TCP_PSH			0x08
#define TCP_ACK			0x10

/* Packed wire-format headers. */
struct eth_hdr {
	u8 dst[ETH_ALEN];
	u8 src[ETH_ALEN];
	u16 type;
} __attribute__((packed));

struct arp_hdr {
	u16 hw_type;
	u16 proto_type;
	u8 hw_len;
	u8 proto_len;
	u16 opcode;
	u8 sender_mac[ETH_ALEN];
	u32 sender_ip;
	u8 target_mac[ETH_ALEN];
	u32 target_ip;
} __attribute__((packed));

struct ip_hdr {
	u8 version_ihl;
	u8 tos;
	u16 total_len;
	u16 id;
	u16 frag;
	u8 ttl;
	u8 proto;
	u16 checksum;
	u32 src;
	u32 dst;
} __attribute__((packed));

struct icmp_hdr {
	u8 type;
	u8 code;
	u16 checksum;
	u16 id;
	u16 seq;
} __attribute__((packed));

struct udp_hdr {
	u16 sport;
	u16 dport;
	u16 len;
	u16 checksum;
} __attribute__((packed));

struct tcp_hdr {
	u16 sport;
	u16 dport;
	u32 seq;
	u32 ack;
	u8 data_off;
	u8 flags;
	u16 window;
	u16 checksum;
	u16 urgent;
} __attribute__((packed));

struct net_stats {
	u64 rx_packets;
	u64 tx_packets;
	u64 rx_bytes;
	u64 tx_bytes;
	u64 rx_dropped;
	u64 tx_errors;
};

/* Addresses are stored as a|b<<8|c<<16|d<<24 so a direct u32 store puts
 * the octets on the wire in the right order on little-endian x86.
 */
static inline u32 net_ip4(u8 a, u8 b, u8 c, u8 d)
{
	return (u32)a | ((u32)b << 8) | ((u32)c << 16) | ((u32)d << 24);
}

static inline u16 net_htons(u16 v)
{
	return (u16)((v << 8) | (v >> 8));
}

static inline u16 net_ntohs(u16 v)
{
	return net_htons(v);
}

static inline u32 net_htonl(u32 v)
{
	return ((v & 0xff) << 24) | ((v & 0xff00) << 8) |
	       ((v >> 8) & 0xff00) | ((v >> 24) & 0xff);
}

static inline u32 net_ntohl(u32 v)
{
	return net_htonl(v);
}

/* Driver entry points.  Each driver registers exactly one netdev. */
struct netdev_ops {
	const char *name;
	int (*send)(const void *frame, u32 len);
	int (*receive)(const u8 **frame, u32 *len);
	void (*get_mac)(u8 mac[ETH_ALEN]);
};

int net_register_device(const struct netdev_ops *ops);
const char *net_device_name(void);
int virtio_net_init(void);
int rtl8168_init(void);
int virtio_net_receive(const u8 **frame, u32 *len);
int virtio_net_send_frame(const void *frame, u32 len);
int net_ready(void);
int net_send_frame(const void *frame, u32 len);
int net_receive_raw(const u8 **frame, u32 *len);

/* Core (net/net.c). */
int net_init(void);
void net_poll(void);
void net_get_mac(u8 mac[ETH_ALEN]);
u32 net_local_ip(void);
u32 net_netmask(void);
u32 net_gateway_ip(void);
u32 net_dns_ip(void);
void net_set_ip(u32 ip, u32 mask, u32 gateway, u32 dns);
int net_dhcp_configure(void);
int net_dhcp_renew(void);
int net_dhcp_release(void);
u32 net_dhcp_lease_seconds(void);
void net_print_info(void);
void net_print_stats(void);
const struct net_stats *net_stats(void);

int net_parse_ip(const char *s, u32 *out);
void net_format_ip(u32 ip, char *buf, u32 size);

/* Neighbour resolution (net/arp.c). */
int net_arp_resolve(u32 ip, u8 mac[ETH_ALEN], u32 timeout_ms);
void arp_input(const u8 *frame, u32 len);

/* IPv4 and ICMP (net/ipv4.c). */
u32 net_csum_add(u32 sum, const void *data, u32 len);
u16 net_csum_fold(u32 sum);
u16 net_csum_pseudo(u32 src, u32 dst, u8 proto, const void *data, u32 len);
int ip_send(u32 dst, u8 proto, const void *payload, u32 len);
void ip_input(const u8 *frame, u32 len);
int net_ping(u32 ip, u32 count);
int net_ping_ex(u32 ip, u32 count, u32 payload_len);

/* UDP (net/udp.c). */
int net_udp_send(u32 ip, u16 dport, u16 sport, const void *data, u32 len);
int net_udp_bind(u16 port);
void net_udp_unbind(u16 port);
int net_udp_recv(u32 *ip, u16 *port, void *buf, u32 max, u32 timeout_ms);
int net_udp_recv_on(u16 local_port, u32 *ip, u16 *port, void *buf, u32 max,
		    u32 timeout_ms);
void net_udp_flush(void);
void udp_input(const u8 *pkt, u32 len, u32 src, u32 dst);

/* TCP client (net/tcp.c). */
typedef int (*net_tcp_data_callback)(const u8 *data, u32 len, void *arg);
int net_tcp_request(u32 ip, u16 port, const void *req, u32 reqlen,
		    void *resp, u32 max, u32 timeout_ms);
int net_tcp_request_stream(u32 ip, u16 port, const void *req, u32 reqlen,
			   net_tcp_data_callback callback, void *arg,
			   u32 timeout_ms);
void tcp_input(const u8 *pkt, u32 len, u32 src, u32 dst);
int net_tcp_open(u32 ip, u16 port, u32 timeout_ms);
int net_tcp_send(int id, const void *data, u32 len);
int net_tcp_poll(int id);
int net_tcp_recv(int id, void *buf, u32 max, u32 timeout_ms);
int net_tcp_shutdown(int id, int how);
void net_tcp_close(int id);

/* DNS over UDP (net/dns.c). */
int net_dns_lookup(const char *name, u32 *out_ip, u32 timeout_ms);
int net_dns_lookup6(const char *name, u8 out_ip6[16], u32 timeout_ms);

/* IPv6 link-local addressing, ICMPv6 echo and neighbour discovery. */
void net_ipv6_local(u8 addr[16]);
int net_ipv6_format(const u8 addr[16], char *buf, u32 size);
int net_ipv6_parse(const char *text, u8 addr[16]);
int net_ipv6_ping(const u8 addr[16], u32 count);
void ipv6_input(const u8 *frame, u32 len);
void net_print_ipv6_info(void);

/* Destination-prefix routing (net/route.c). */
void net_route_reset(void);
int net_route_add(u32 dst, u32 mask, u32 gateway);
int net_route_lookup(u32 dst, u32 *nexthop);
void net_route_show(void);


#define IO_NET_DHCP 1
#define IO_NET_PING 2
#define IO_NET_UDP 3
#define IO_NET_TCP 4
#define IO_NET_DNS 5
#define IO_NET_ROUTE 6
#define IO_NET_FW 7
#define IO_NET_TCPSTREAM 8
#define IO_NET_NTP 9

long io_net_cmd(unsigned int op, const char *in, char *out, size_t outlen);
long io_net_connect(unsigned int ip, unsigned int port,
		    unsigned int timeout_ms);
long io_net_send(long fd, const void *buf, size_t len);
long io_net_recv(long fd, void *buf, size_t len, unsigned int timeout_ms);
long io_net_close(long fd);
long io_net_dns(const char *host, unsigned int *out_ip);
long io_net_dns6(const char *host, unsigned char out_ip6[16]);

#ifdef __cplusplus
}
#endif

#endif /* _IRONOS_IO_NET_H */
