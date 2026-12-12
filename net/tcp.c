/* SPDX-License-Identifier: GPL-2.0 */
/*
 * One synchronous TCP client.  The last transmitted segment that needs an
 * acknowledgement is copied into pending_data, so a dropped SYN or data
 * segment is retransmitted with the same sequence number and exponential
 * RTO.  No listen/server state machine yet.
 */

#include <kernel/net.h>
#include <kernel/printk.h>
#include <kernel/string.h>
#include <kernel/timer.h>
#include <kernel/types.h>

#define TCP_WINDOW		2048
#define TCP_RX_MAX		2048
#define TCP_MSS			(NET_MTU - 40)
#define TCP_RTO_MIN		1000
#define TCP_MAX_RETRIES		5

#define TCP_STATE_IDLE		0
#define TCP_STATE_SYN_SENT	1
#define TCP_STATE_ESTABLISHED	2

#define TCP_SEQ_LT(a, b)		((s32)((a) - (b)) < 0)
#define TCP_SEQ_LE(a, b)		((s32)((a) - (b)) <= 0)

static struct tcp_conn {
	int state;
	int rst;
	int failed;
	u32 rip;
	u16 rport;
	u16 lport;
	u32 snd_nxt;
	u32 snd_una;
	u32 rcv_nxt;
	u32 rxlen;
	int got_fin;
	u8 rxbuf[TCP_RX_MAX];
	net_tcp_data_callback data_callback;
	void *data_callback_arg;

	int pending;
	u8 pending_flags;
	u32 pending_seq;
	u32 pending_len;
	u32 pending_retries;
	u64 pending_at;
	u8 pending_data[TCP_MSS];
} tc;

static int tcp_send_seg(u32 dst, u16 dport, u16 sport, u32 seq, u32 ack,
			u8 flags, const void *data, u32 len){
	u8 pkt[NET_MTU];
	struct tcp_hdr *th = (struct tcp_hdr *)pkt;

	if ((u32)sizeof(*th) + len > sizeof(pkt))
		return -1;

	memset(pkt, 0, sizeof(*th));
	th->sport = net_htons(sport);
	th->dport = net_htons(dport);
	th->seq = net_htonl(seq);
	th->ack = net_htonl(ack);
	th->data_off = 0x50;
	th->flags = flags;
	th->window = net_htons(TCP_WINDOW);

	if (len)
		memcpy(pkt + sizeof(*th), data, len);

	th->checksum = net_csum_pseudo(net_local_ip(), dst, IP_PROTO_TCP,
				       pkt, (u32)sizeof(*th) + len);

	return ip_send(dst, IP_PROTO_TCP, pkt, (u32)sizeof(*th) + len);
}

static void tcp_clear_pending(void)
{
	tc.pending = 0;
	tc.pending_len = 0;
	tc.pending_retries = 0;
}

static int tcp_arm(u32 seq, u8 flags, const void *data, u32 len)
{
	if (len > sizeof(tc.pending_data))
		return -1;

	tc.pending = 1;
	tc.pending_flags = flags;
	tc.pending_seq = seq;
	tc.pending_len = len;
	tc.pending_retries = 0;
	tc.pending_at = get_jiffies() + TCP_RTO_MIN;
	if (len)
		memcpy(tc.pending_data, data, len);
	return 0;
}

static void tcp_ack(u32 ack, u8 flags)
{
	if (!(flags & TCP_ACK))
		return;

	if (TCP_SEQ_LT(ack, tc.snd_una) || TCP_SEQ_LT(tc.snd_nxt, ack)) {
		tc.failed = 1;
		return;
	}

	if (TCP_SEQ_LT(tc.snd_una, ack))
		tc.snd_una = ack;

	if (tc.pending &&
	    TCP_SEQ_LE(tc.pending_seq + tc.pending_len, ack))
		tcp_clear_pending();
}

static int tcp_retransmit(void)
{
	u64 now;
	u32 backoff;

	if (!tc.pending)
		return 0;

	now = get_jiffies();
	if (now < tc.pending_at)
		return 0;

	if (tc.pending_retries >= TCP_MAX_RETRIES) {
		tc.failed = 1;
		return -1;
	}

	if (tcp_send_seg(tc.rip, tc.rport, tc.lport, tc.pending_seq,
			 tc.rcv_nxt, tc.pending_flags, tc.pending_data,
			 tc.pending_len) < 0) {
		tc.failed = 1;
		return -1;
	}

	tc.pending_retries++;
	backoff = tc.pending_retries > 4 ? 16 : (1u << tc.pending_retries);
	tc.pending_at = now + (u64)TCP_RTO_MIN * backoff;
	return 1;
}

void tcp_input(const u8 *pkt, u32 len, u32 src, u32 dst)
{
	const struct tcp_hdr *th = (const struct tcp_hdr *)pkt;
	u32 hlen;
	u32 dlen;
	u32 seq;
	u32 ack;
	u8 flags;
	const u8 *data;

	if (len < sizeof(*th))
		return;

	hlen = (u32)(th->data_off >> 4) * 4;
	if (hlen < sizeof(*th) || hlen > len)
		return;

	if (net_csum_pseudo(src, dst, IP_PROTO_TCP, pkt, len) != 0)
		return;

	if (src != tc.rip || net_ntohs(th->dport) != tc.lport ||
	    net_ntohs(th->sport) != tc.rport)
		return;

	seq = net_ntohl(th->seq);
	ack = net_ntohl(th->ack);
	flags = th->flags;
	data = pkt + hlen;
	dlen = len - hlen;

	if (flags & TCP_RST) {
		tc.rst = 1;
		tc.state = TCP_STATE_IDLE;
		return;
	}

	if (tc.state == TCP_STATE_SYN_SENT && (flags & TCP_SYN) &&
	    (flags & TCP_ACK)) {
		if (ack != tc.snd_nxt)
			return;
		tc.rcv_nxt = seq + 1;
		tc.snd_una = ack;
		tcp_clear_pending();
		tc.state = TCP_STATE_ESTABLISHED;
		tcp_send_seg(tc.rip, tc.rport, tc.lport, tc.snd_nxt,
			     tc.rcv_nxt, TCP_ACK, NULL, 0);
		return;
	}

	if (tc.state != TCP_STATE_ESTABLISHED)
		return;

	tcp_ack(ack, flags);
	if (tc.failed)
		return;

	if (dlen > 0) {
		if (seq == tc.rcv_nxt) {
			if (tc.data_callback) {
				if (tc.data_callback(data, dlen,
						     tc.data_callback_arg) < 0) {
					tc.failed = 1;
					return;
				}
			} else {
				u32 copy = dlen;

				if (tc.rxlen + copy > TCP_RX_MAX)
					copy = TCP_RX_MAX - tc.rxlen;
				memcpy(tc.rxbuf + tc.rxlen, data, copy);
				tc.rxlen += copy;
			}
			tc.rcv_nxt = seq + dlen;
		}
		tcp_send_seg(tc.rip, tc.rport, tc.lport, tc.snd_nxt,
			     tc.rcv_nxt, TCP_ACK, NULL, 0);
	}

	if (flags & TCP_FIN) {
		if (seq + dlen == tc.rcv_nxt) {
			tc.rcv_nxt++;
			tc.got_fin = 1;
			tcp_send_seg(tc.rip, tc.rport, tc.lport, tc.snd_nxt,
				     tc.rcv_nxt, TCP_ACK, NULL, 0);
		}
	}
}

/* 0 = done, 1 = deadline expired, -1 = reset / retry exhausted. */
static int tcp_wait(u64 deadline, int (*done)(void))
{
	while (get_jiffies() < deadline) {
		if (done && done())
			return 0;
		if (tc.rst || tc.failed)
			return -1;
		if (tcp_retransmit() < 0)
			return -1;
		net_poll();
	}

	if (done && done())
		return 0;
	return 1;
}

static int syn_done(void)
{
	return tc.state == TCP_STATE_ESTABLISHED;
}

static int data_acked(void)
{
	return tc.snd_una == tc.snd_nxt;
}

static int data_arrived(void)
{
	return tc.rxlen > 0 || tc.got_fin;
}

static int tcp_request(u32 ip, u16 port, const void *req, u32 reqlen,
		       void *resp, u32 max,
		       net_tcp_data_callback callback, void *arg,
		       u32 timeout_ms)
{
	u8 mac[ETH_ALEN];
	u64 deadline;
	int ret = -1;
	u32 copy;

	if (!net_ready() || !net_local_ip() || !ip || !port)
		return -1;

	if (reqlen > TCP_MSS || (reqlen && !req))
		return -1;

	if (net_arp_resolve(ip, mac, 2000) < 0)
		return -1;

	memset(&tc, 0, sizeof(tc));
	tc.rip = ip;
	tc.rport = port;
	tc.lport = (u16)(40000 + (get_jiffies() & 0x3fff));
	tc.snd_nxt = 0x10000000UL;
	tc.snd_una = tc.snd_nxt;
	tc.state = TCP_STATE_SYN_SENT;
	tc.data_callback = callback;
	tc.data_callback_arg = arg;

	if (tcp_send_seg(ip, port, tc.lport, tc.snd_nxt, 0,
			 TCP_SYN, NULL, 0) < 0)
		return -1;
	if (tcp_arm(tc.snd_nxt, TCP_SYN, NULL, 0) < 0)
		return -1;
	tc.snd_nxt++;

	deadline = get_jiffies() + 2500;
	if (tcp_wait(deadline, syn_done) != 0)
		return -1;

	if (reqlen > 0) {
		u32 data_seq = tc.snd_nxt;

		if (tcp_send_seg(ip, port, tc.lport, data_seq, tc.rcv_nxt,
				 TCP_PSH | TCP_ACK, req, reqlen) < 0)
			return -1;
		if (tcp_arm(data_seq, TCP_PSH | TCP_ACK, req, reqlen) < 0)
			return -1;
		tc.snd_nxt += reqlen;

		deadline = get_jiffies() + 2500;
		if (tcp_wait(deadline, data_acked) != 0)
			return -1;
	}

	deadline = get_jiffies() + timeout_ms;
	(void)tcp_wait(deadline, data_arrived);

	if (callback) {
		if (!tc.rst && !tc.failed && tc.got_fin)
			ret = 0;
	} else {
		copy = tc.rxlen;
		if (copy > max)
			copy = max;
		if (resp && copy)
			memcpy(resp, tc.rxbuf, copy);
		ret = (int)copy;
	}

	if (!tc.rst && !tc.failed) {
		tcp_send_seg(ip, port, tc.lport, tc.snd_nxt, tc.rcv_nxt,
			     TCP_FIN | TCP_ACK, NULL, 0);
		tc.snd_nxt++;
		deadline = get_jiffies() + 300;
		(void)tcp_wait(deadline, NULL);
	}

	tc.state = TCP_STATE_IDLE;

	return ret;
}

int net_tcp_request(u32 ip, u16 port, const void *req, u32 reqlen,
		    void *resp, u32 max, u32 timeout_ms)
{
	return tcp_request(ip, port, req, reqlen, resp, max, NULL, NULL,
			   timeout_ms);
}

int net_tcp_request_stream(u32 ip, u16 port, const void *req, u32 reqlen,
			   net_tcp_data_callback callback, void *arg,
			   u32 timeout_ms)
{
	if (!callback)
		return -1;
	return tcp_request(ip, port, req, reqlen, NULL, 0, callback, arg,
			   timeout_ms);
}
