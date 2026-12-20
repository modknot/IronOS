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

#define TCP_WINDOW		16384
#define TCP_RX_MAX		32768
#define TCP_MSS			(NET_MTU - 40)
#define TCP_RTO_MIN		1000
#define TCP_MAX_RETRIES		5

#define TCP_STATE_IDLE		0
#define TCP_STATE_SYN_SENT	1
#define TCP_STATE_ESTABLISHED	2

#define TCP_SEQ_LT(a, b)		((s32)((a) - (b)) < 0)
#define TCP_SEQ_LE(a, b)		((s32)((a) - (b)) <= 0)

#define TCP_MAX_CONNS 4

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
} tcp_conns[TCP_MAX_CONNS];
static struct tcp_conn *cur;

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
	u16 win = TCP_WINDOW;

	if (cur && cur->state == TCP_STATE_ESTABLISHED && !cur->data_callback) {
		u32 avail = TCP_RX_MAX - cur->rxlen;

		if (avail < win)
			win = (u16)avail;
	}
	th->window = net_htons(win);

	if (len)
		memcpy(pkt + sizeof(*th), data, len);

	th->checksum = net_csum_pseudo(net_local_ip(), dst, IP_PROTO_TCP,
				       pkt, (u32)sizeof(*th) + len);

	return ip_send(dst, IP_PROTO_TCP, pkt, (u32)sizeof(*th) + len);
}

static void tcp_clear_pending(void)
{
	cur->pending = 0;
	cur->pending_len = 0;
	cur->pending_retries = 0;
}

static int tcp_arm(u32 seq, u8 flags, const void *data, u32 len)
{
	if (len > sizeof(cur->pending_data))
		return -1;

	cur->pending = 1;
	cur->pending_flags = flags;
	cur->pending_seq = seq;
	cur->pending_len = len;
	cur->pending_retries = 0;
	cur->pending_at = get_jiffies() + TCP_RTO_MIN;
	if (len)
		memcpy(cur->pending_data, data, len);
	return 0;
}

static void tcp_ack(u32 ack, u8 flags)
{
	if (!(flags & TCP_ACK))
		return;

	if (TCP_SEQ_LT(ack, cur->snd_una) || TCP_SEQ_LT(cur->snd_nxt, ack)) {
		cur->failed = 1;
		return;
	}

	if (TCP_SEQ_LT(cur->snd_una, ack))
		cur->snd_una = ack;

	if (cur->pending &&
	    TCP_SEQ_LE(cur->pending_seq + cur->pending_len, ack))
		tcp_clear_pending();
}

static int tcp_retransmit(void)
{
	u64 now;
	u32 backoff;

	if (!cur->pending)
		return 0;

	now = get_jiffies();
	if (now < cur->pending_at)
		return 0;

	if (cur->pending_retries >= TCP_MAX_RETRIES) {
		cur->failed = 1;
		return -1;
	}

	if (tcp_send_seg(cur->rip, cur->rport, cur->lport, cur->pending_seq,
			 cur->rcv_nxt, cur->pending_flags, cur->pending_data,
			 cur->pending_len) < 0) {
		cur->failed = 1;
		return -1;
	}

	cur->pending_retries++;
	backoff = cur->pending_retries > 4 ? 16 : (1u << cur->pending_retries);
	cur->pending_at = now + (u64)TCP_RTO_MIN * backoff;
	return 1;
}

static void tcp_input_conn(const u8 *pkt, u32 len, u32 src, u32 dst)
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

	seq = net_ntohl(th->seq);
	ack = net_ntohl(th->ack);
	flags = th->flags;
	data = pkt + hlen;
	dlen = len - hlen;

	if (flags & TCP_RST) {
		cur->rst = 1;
		cur->state = TCP_STATE_IDLE;
		return;
	}

	if (cur->state == TCP_STATE_SYN_SENT && (flags & TCP_SYN) &&
	    (flags & TCP_ACK)) {
		if (ack != cur->snd_nxt)
			return;
		cur->rcv_nxt = seq + 1;
		cur->snd_una = ack;
		tcp_clear_pending();
		cur->state = TCP_STATE_ESTABLISHED;
		tcp_send_seg(cur->rip, cur->rport, cur->lport, cur->snd_nxt,
			     cur->rcv_nxt, TCP_ACK, NULL, 0);
		return;
	}

	if (cur->state != TCP_STATE_ESTABLISHED)
		return;

	tcp_ack(ack, flags);
	if (cur->failed)
		return;

	if (dlen > 0) {
		if (seq == cur->rcv_nxt) {
			if (cur->data_callback) {
				if (cur->data_callback(data, dlen,
						     cur->data_callback_arg) < 0) {
					cur->failed = 1;
					return;
				}
				cur->rcv_nxt = seq + dlen;
			} else if (TCP_RX_MAX - cur->rxlen >= dlen) {
				memcpy(cur->rxbuf + cur->rxlen, data, dlen);
				cur->rxlen += dlen;
				cur->rcv_nxt = seq + dlen;
			}
		}
		tcp_send_seg(cur->rip, cur->rport, cur->lport, cur->snd_nxt,
			     cur->rcv_nxt, TCP_ACK, NULL, 0);
	}

	if (flags & TCP_FIN) {
		if (seq + dlen == cur->rcv_nxt) {
			cur->rcv_nxt++;
			cur->got_fin = 1;
			tcp_send_seg(cur->rip, cur->rport, cur->lport, cur->snd_nxt,
				     cur->rcv_nxt, TCP_ACK, NULL, 0);
		}
	}
}

void tcp_input(const u8 *pkt, u32 len, u32 src, u32 dst)
{
	const struct tcp_hdr *th = (const struct tcp_hdr *)pkt;
	struct tcp_conn *saved = cur;
	u16 dport;
	u16 sport;
	int i;

	if (len < sizeof(*th))
		return;
	dport = net_ntohs(th->dport);
	sport = net_ntohs(th->sport);
	for (i = 0; i < TCP_MAX_CONNS; i++) {
		struct tcp_conn *c = &tcp_conns[i];

		if (c->state == TCP_STATE_IDLE || c->rip != src ||
		    c->lport != dport || c->rport != sport)
			continue;
		cur = c;
		tcp_input_conn(pkt, len, src, dst);
	}
	cur = saved;
}

/* 0 = done, 1 = deadline expired, -1 = reset / retry exhausted. */
static int tcp_wait(u64 deadline, int (*done)(void))
{
	while (get_jiffies() < deadline) {
		if (done && done())
			return 0;
		if (cur->rst || cur->failed)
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
	return cur->state == TCP_STATE_ESTABLISHED;
}

static int data_acked(void)
{
	return cur->snd_una == cur->snd_nxt;
}

static int data_arrived(void)
{
	return cur->rxlen > 0 || cur->got_fin;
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

	cur = NULL;
	for (u32 i = 0; i < TCP_MAX_CONNS; i++) {
		if (tcp_conns[i].state == TCP_STATE_IDLE) {
			cur = &tcp_conns[i];
			break;
		}
	}
	if (!cur)
		return -1;
	memset(cur, 0, sizeof(*cur));
	cur->rip = ip;
	cur->rport = port;
	cur->lport = (u16)(40000 + (u32)(cur - tcp_conns) * 4000 +
			   (get_jiffies() & 0x3fff));
	cur->snd_nxt = 0x10000000UL;
	cur->snd_una = cur->snd_nxt;
	cur->state = TCP_STATE_SYN_SENT;
	cur->data_callback = callback;
	cur->data_callback_arg = arg;

	if (tcp_send_seg(ip, port, cur->lport, cur->snd_nxt, 0,
			 TCP_SYN, NULL, 0) < 0)
		return -1;
	if (tcp_arm(cur->snd_nxt, TCP_SYN, NULL, 0) < 0)
		return -1;
	cur->snd_nxt++;

	deadline = get_jiffies() + 2500;
	if (tcp_wait(deadline, syn_done) != 0)
		return -1;

	if (reqlen > 0) {
		u32 data_seq = cur->snd_nxt;

		if (tcp_send_seg(ip, port, cur->lport, data_seq, cur->rcv_nxt,
				 TCP_PSH | TCP_ACK, req, reqlen) < 0)
			return -1;
		if (tcp_arm(data_seq, TCP_PSH | TCP_ACK, req, reqlen) < 0)
			return -1;
		cur->snd_nxt += reqlen;

		deadline = get_jiffies() + 2500;
		if (tcp_wait(deadline, data_acked) != 0)
			return -1;
	}

	deadline = get_jiffies() + timeout_ms;
	(void)tcp_wait(deadline, data_arrived);

	if (callback) {
		if (!cur->rst && !cur->failed && cur->got_fin)
			ret = 0;
	} else {
		copy = cur->rxlen;
		if (copy > max)
			copy = max;
		if (resp && copy)
			memcpy(resp, cur->rxbuf, copy);
		ret = (int)copy;
	}

	if (!cur->rst && !cur->failed) {
		tcp_send_seg(ip, port, cur->lport, cur->snd_nxt, cur->rcv_nxt,
			     TCP_FIN | TCP_ACK, NULL, 0);
		cur->snd_nxt++;
		deadline = get_jiffies() + 300;
		(void)tcp_wait(deadline, NULL);
	}

	cur->state = TCP_STATE_IDLE;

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

/* Persistent stream connection used by TLS and interactive protocols. */
int net_tcp_open(u32 ip, u16 port, u32 timeout_ms)
{
	u8 mac[ETH_ALEN];
	u64 deadline;
	int slot = -1;

	if (!net_ready() || !net_local_ip() || !ip || !port)
		return -1;
	if (net_arp_resolve(ip, mac, 2000) < 0)
		return -1;
	for (int i = 0; i < TCP_MAX_CONNS; i++) {
		if (tcp_conns[i].state == TCP_STATE_IDLE) {
			slot = i;
			break;
		}
	}
	if (slot < 0)
		return -1;
	cur = &tcp_conns[slot];
	memset(cur, 0, sizeof(*cur));
	cur->rip = ip;
	cur->rport = port;
	cur->lport = (u16)(40000 + (u32)slot * 4000 +
			   (get_jiffies() & 0x3ff));
	cur->snd_nxt = 0x10000000UL + (u32)slot * 0x1000000UL;
	cur->snd_una = cur->snd_nxt;
	cur->state = TCP_STATE_SYN_SENT;
	if (tcp_send_seg(ip, port, cur->lport, cur->snd_nxt, 0,
			 TCP_SYN, NULL, 0) < 0 ||
	    tcp_arm(cur->snd_nxt, TCP_SYN, NULL, 0) < 0) {
		cur->state = TCP_STATE_IDLE;
		return -1;
	}
	cur->snd_nxt++;
	deadline = get_jiffies() + (timeout_ms ? timeout_ms : 3000);
	if (tcp_wait(deadline, syn_done) != 0) {
		cur->state = TCP_STATE_IDLE;
		return -1;
	}
	return slot;
}

int net_tcp_send(int id, const void *data, u32 len)
{
	const u8 *p = data;

	if (id < 0 || id >= TCP_MAX_CONNS)
		return -1;
	cur = &tcp_conns[id];
	if (cur->state != TCP_STATE_ESTABLISHED)
		return -1;
	while (len) {
		u32 chunk = len > TCP_MSS ? TCP_MSS : len;
		u32 seq = cur->snd_nxt;
		u64 deadline;

		if (tcp_send_seg(cur->rip, cur->rport, cur->lport, seq,
				 cur->rcv_nxt, TCP_PSH | TCP_ACK, p, chunk) < 0)
			return -1;
		if (tcp_arm(seq, TCP_PSH | TCP_ACK, p, chunk) < 0)
			return -1;
		cur->snd_nxt += chunk;
		deadline = get_jiffies() + 5000;
		if (tcp_wait(deadline, data_acked) != 0 ||
		    cur->rst || cur->failed)
			return -1;
		p += chunk;
		len -= chunk;
	}
	return 0;
}

int net_tcp_recv(int id, void *buf, u32 max, u32 timeout_ms)
{
	u64 deadline;
	u32 copy;

	if (id < 0 || id >= TCP_MAX_CONNS)
		return -1;
	cur = &tcp_conns[id];
	if (cur->rxlen == 0 && !cur->got_fin && !cur->failed && !cur->rst) {
		deadline = get_jiffies() + timeout_ms;
		(void)tcp_wait(deadline, data_arrived);
	}
	if (cur->rxlen > 0) {
		copy = cur->rxlen;
		if (copy > max)
			copy = max;
		memcpy(buf, cur->rxbuf, copy);
		if (copy < cur->rxlen)
			memmove(cur->rxbuf, cur->rxbuf + copy,
				cur->rxlen - copy);
		cur->rxlen -= copy;
		if (cur->state == TCP_STATE_ESTABLISHED)
			tcp_send_seg(cur->rip, cur->rport, cur->lport,
				     cur->snd_nxt, cur->rcv_nxt, TCP_ACK,
				     NULL, 0);
		return (int)copy;
	}
	if (cur->got_fin && !cur->failed && !cur->rst)
		return 0;
	return -1;
}

void net_tcp_close(int id)
{
	u64 deadline;

	if (id < 0 || id >= TCP_MAX_CONNS)
		return;
	cur = &tcp_conns[id];
	if (cur->state == TCP_STATE_ESTABLISHED && !cur->rst &&
	    !cur->failed) {
		tcp_send_seg(cur->rip, cur->rport, cur->lport, cur->snd_nxt,
			     cur->rcv_nxt, TCP_FIN | TCP_ACK, NULL, 0);
		cur->snd_nxt++;
		deadline = get_jiffies() + 300;
		(void)tcp_wait(deadline, NULL);
	}
	cur->state = TCP_STATE_IDLE;
}
