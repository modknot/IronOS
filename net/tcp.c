/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Synchronous TCP client and passive-open server.  Unacknowledged stream data
 * stays in the per-connection unacked ring for retransmission; listeners own
 * no sequence state, accepted children are matched by remote tuple.
 */

#include <kernel/net.h>
#include <kernel/printk.h>
#include <kernel/string.h>
#include <kernel/timer.h>
#include <kernel/types.h>

#define TCP_WINDOW		65535
#define TCP_RX_MAX		65536
#define TCP_MSS			(NET_MTU - 40)
#define TCP_RTO_MIN		1000
#define TCP_RTO_MAX		16000
#define TCP_MAX_RETRIES		5
#define TCP_RCV_WSCALE		2
#define TCP_MAX_UNACK		16

struct tcp_seg {
	u32 seq;
	u16 len;
	u16 flags;
	u8 data[TCP_MSS];
};

#define TCP_STATE_IDLE		0
#define TCP_STATE_SYN_SENT	1
#define TCP_STATE_ESTABLISHED	2
#define TCP_STATE_LISTEN	3

#define TCP_SEQ_LT(a, b)		((s32)((a) - (b)) < 0)
#define TCP_SEQ_LE(a, b)		((s32)((a) - (b)) <= 0)

#define TCP_MAX_CONNS 16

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

	u8 accepted;
	u8 synack;
	u8 passive;
	u32 iss;
	u64 syn_at;
	u32 syn_retries;

	int pending;
	u8 pending_flags;
	u32 pending_seq;
	u32 pending_len;
	u32 pending_retries;
	u64 pending_at;
	u8 pending_data[TCP_MSS];

	u16 peer_mss;
	u32 snd_wscale;
	u32 rcv_wscale;
	u32 snd_wnd;
	u32 cwnd;
	u32 ssthresh;
	u32 dup_acks;
	u32 rto_ms;
	u32 stream_retries;
	u64 stream_at;
	u32 unacked_head;
	u32 unacked_count;
	struct tcp_seg unacked[TCP_MAX_UNACK];
	u8 shut_rd;
	u8 shut_wr;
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
	u32 win = TCP_WINDOW;

	if (cur && cur->state == TCP_STATE_ESTABLISHED) {
		u32 avail = TCP_RX_MAX - cur->rxlen;

		if (!(flags & TCP_SYN)) {
			avail >>= cur->rcv_wscale;
			if (avail > 65535)
				avail = 65535;
			th->window = net_htons((u16)avail);
		} else {
			th->window = net_htons((u16)avail > TCP_WINDOW ?
					       TCP_WINDOW : (u16)avail);
		}
	} else {
		th->window = net_htons((u16)win);
	}

	if (len)
		memcpy(pkt + sizeof(*th), data, len);

	th->checksum = net_csum_pseudo(net_local_ip(), dst, IP_PROTO_TCP,
				       pkt, (u32)sizeof(*th) + len);

	return ip_send(dst, IP_PROTO_TCP, pkt, (u32)sizeof(*th) + len);
}

static int tcp_send_syn(u32 dst, u16 dport, u16 sport, u32 seq, struct tcp_conn *c)
{
	u8 pkt[NET_MTU];
	struct tcp_hdr *th = (struct tcp_hdr *)pkt;
	u8 *opt = pkt + sizeof(*th);
	u16 mss = TCP_MSS;

	memset(pkt, 0, sizeof(*th) + 12);
	th->sport = net_htons(sport);
	th->dport = net_htons(dport);
	th->seq = net_htonl(seq);
	th->ack = 0;
	th->data_off = (u8)(((sizeof(*th) + 12) / 4) << 4);
	th->flags = TCP_SYN;
	th->window = net_htons(TCP_WINDOW);
	opt[0] = 2;
	opt[1] = 4;
	opt[2] = (u8)(mss >> 8);
	opt[3] = (u8)(mss & 0xff);
	opt[4] = 1;
	opt[5] = 1;
	opt[6] = 3;
	opt[7] = 3;
	opt[8] = (u8)c->rcv_wscale;
	opt[9] = 4;
	opt[10] = 2;
	opt[11] = 0;
	th->checksum = net_csum_pseudo(net_local_ip(), dst, IP_PROTO_TCP,
				       pkt, (u32)sizeof(*th) + 12);
	return ip_send(dst, IP_PROTO_TCP, pkt, (u32)sizeof(*th) + 12);
}

static void tcp_parse_syn_options(struct tcp_conn *c, const u8 *pkt,
				  u32 hlen, u32 len)
{
	const u8 *opt = pkt + sizeof(struct tcp_hdr);
	const u8 *end = pkt + (hlen < len ? hlen : len);
	u32 mss = TCP_MSS;

	while (opt < end) {
		u8 kind = *opt++;

		if (kind == 0)
			break;
		if (kind == 1)
			continue;
		if (opt >= end)
			break;
		{
			u8 olen = *opt++;

			if (olen < 2 || opt + olen - 2 > end)
				break;
			if (kind == 2 && olen == 4) {
				u32 v = ((u32)opt[0] << 8) | opt[1];

				if (v >= 536 && v < mss)
					mss = v;
			} else if (kind == 3 && olen == 3) {
				if (opt[0] <= 14)
					c->snd_wscale = opt[0];
			}
			opt += olen - 2;
		}
	}
	c->peer_mss = (u16)mss;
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

static u32 tcp_stream_inflight(const struct tcp_conn *c)
{
	u32 used = 0;
	u32 i;

	for (i = 0; i < c->unacked_count; i++) {
		const struct tcp_seg *seg =
			&c->unacked[(c->unacked_head + i) % TCP_MAX_UNACK];

		used += seg->len;
	}
	return used;
}

static void tcp_stream_drop_acked(struct tcp_conn *c, u32 ack, u32 *acked_out)
{
	u32 acked = 0;

	while (c->unacked_count) {
		struct tcp_seg *seg = &c->unacked[c->unacked_head];

		if (TCP_SEQ_LE(seg->seq + seg->len, ack)) {
			acked += seg->len;
			c->unacked_head = (c->unacked_head + 1) % TCP_MAX_UNACK;
			c->unacked_count--;
			continue;
		}
		if (TCP_SEQ_LT(seg->seq, ack)) {
			u32 cut = ack - seg->seq;

			if (cut < seg->len) {
				memmove(seg->data, seg->data + cut,
					seg->len - cut);
				seg->seq += cut;
				seg->len = (u16)(seg->len - cut);
				acked += cut;
			}
		}
		break;
	}
	*acked_out = acked;
}

static void tcp_stream_ack(u32 ack, u8 flags, u16 win_field, u32 old_una)
{
	u32 acked = 0;
	u32 mss;

	if (!cur || cur->state != TCP_STATE_ESTABLISHED || !(flags & TCP_ACK))
		return;
	cur->snd_wnd = (u32)win_field << cur->snd_wscale;
	mss = cur->peer_mss ? cur->peer_mss : TCP_MSS;
	if (TCP_SEQ_LT(old_una, ack) && TCP_SEQ_LE(ack, cur->snd_nxt)) {
		cur->snd_una = ack;
		tcp_stream_drop_acked(cur, ack, &acked);
		if (acked) {
			if (cur->cwnd < cur->ssthresh)
				cur->cwnd += (acked < mss ? acked : mss);
			else
				cur->cwnd += (mss * mss) / (cur->cwnd ? cur->cwnd : mss);
			if (cur->cwnd < mss)
				cur->cwnd = mss;
			if (cur->cwnd > TCP_MAX_UNACK * mss)
				cur->cwnd = TCP_MAX_UNACK * mss;
			cur->dup_acks = 0;
			cur->stream_retries = 0;
			cur->rto_ms = TCP_RTO_MIN;
			cur->stream_at = get_jiffies() + cur->rto_ms;
		}
	}
	if (old_una == ack && cur->unacked_count && cur->peer_mss &&
	    (flags & TCP_ACK)) {
		cur->dup_acks++;
		if (cur->dup_acks == 3) {
			struct tcp_seg *seg = &cur->unacked[cur->unacked_head];

			cur->ssthresh = cur->cwnd / 2;
			if (cur->ssthresh < 2 * mss)
				cur->ssthresh = 2 * mss;
			cur->cwnd = cur->ssthresh + 3 * mss;
			tcp_send_seg(cur->rip, cur->rport, cur->lport,
				     seg->seq, cur->rcv_nxt, seg->flags,
				     seg->data, seg->len);
			cur->stream_at = get_jiffies() + cur->rto_ms;
		}
	}
}

static int tcp_stream_retransmit(void)
{
	u64 now;
	struct tcp_seg *seg;

	if (!cur || cur->state != TCP_STATE_ESTABLISHED ||
	    !cur->unacked_count)
		return 0;
	now = get_jiffies();
	if (now < cur->stream_at)
		return 0;
	if (cur->stream_retries >= TCP_MAX_RETRIES * 2) {
		cur->failed = 1;
		return -1;
	}
	cur->stream_retries++;
	cur->ssthresh = cur->cwnd / 2;
	if (cur->ssthresh < 2 * TCP_MSS)
		cur->ssthresh = 2 * TCP_MSS;
	cur->cwnd = cur->peer_mss ? cur->peer_mss : TCP_MSS;
	cur->dup_acks = 0;
	seg = &cur->unacked[cur->unacked_head];
	tcp_send_seg(cur->rip, cur->rport, cur->lport, seg->seq,
		     cur->rcv_nxt, seg->flags, seg->data, seg->len);
	cur->rto_ms *= 2;
	if (cur->rto_ms > TCP_RTO_MAX)
		cur->rto_ms = TCP_RTO_MAX;
	cur->stream_at = now + cur->rto_ms;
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
		if (cur->state == TCP_STATE_LISTEN)
			return;
		cur->rst = 1;
		cur->state = TCP_STATE_IDLE;
		return;
	}

	if (cur->passive && (flags & TCP_SYN) && !(flags & TCP_ACK)) {
		tcp_send_seg(cur->rip, cur->rport, cur->lport, cur->iss,
			     cur->rcv_nxt, TCP_SYN | TCP_ACK, NULL, 0);
		cur->syn_at = get_jiffies() + TCP_RTO_MIN;
		return;
	}

	if (cur->state == TCP_STATE_SYN_SENT && (flags & TCP_SYN) &&
	    (flags & TCP_ACK)) {
		if (ack != cur->snd_nxt)
			return;
		cur->rcv_nxt = seq + 1;
		cur->snd_una = ack;
		tcp_clear_pending();
		tcp_parse_syn_options(cur, pkt, hlen, len);
		cur->snd_wnd = net_ntohs(th->window);
		if (cur->snd_wnd < cur->peer_mss)
			cur->snd_wnd = cur->peer_mss;
		cur->cwnd = cur->peer_mss;
		cur->ssthresh = TCP_MAX_UNACK * cur->peer_mss;
		cur->rto_ms = TCP_RTO_MIN;
		cur->state = TCP_STATE_ESTABLISHED;
		tcp_send_seg(cur->rip, cur->rport, cur->lport, cur->snd_nxt,
			     cur->rcv_nxt, TCP_ACK, NULL, 0);
		return;
	}

	if (cur->state != TCP_STATE_ESTABLISHED)
		return;

	{
		u32 prev_una = cur->snd_una;

		tcp_ack(ack, flags);
		if (cur->failed)
			return;
		if (cur->synack && cur->snd_una == cur->snd_nxt)
			cur->synack = 0;
		tcp_stream_ack(ack, flags, net_ntohs(th->window), prev_una);
	}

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

static void tcp_accept_syn(const u8 *pkt, u32 len, u32 src, u32 dst,
			   u32 seq, u16 sport, u16 dport)
{
	const struct tcp_hdr *th = (const struct tcp_hdr *)pkt;
	u32 hlen = (u32)(th->data_off >> 4) * 4;
	struct tcp_conn *c = 0;

	for (int i = 0; i < TCP_MAX_CONNS; i++) {
		if (tcp_conns[i].state == TCP_STATE_IDLE) {
			c = &tcp_conns[i];
			break;
		}
	}
	if (!c)
		return;
	memset(c, 0, sizeof(*c));
	c->rip = src;
	c->rport = sport;
	c->lport = dport;
	c->rcv_nxt = seq + 1;
	c->iss = 0x20000000UL + (u32)(c - tcp_conns) * 0x100000UL;
	c->snd_nxt = c->iss + 1;
	c->snd_una = c->iss;
	c->state = TCP_STATE_ESTABLISHED;
	c->passive = 1;
	c->synack = 1;
	c->peer_mss = TCP_MSS;
	c->rcv_wscale = TCP_RCV_WSCALE;
	c->snd_wnd = TCP_WINDOW;
	c->cwnd = TCP_MSS;
	c->ssthresh = TCP_MAX_UNACK * TCP_MSS;
	c->rto_ms = TCP_RTO_MIN;
	tcp_parse_syn_options(c, pkt, hlen, len);
	cur = c;
	tcp_send_seg(c->rip, c->rport, c->lport, c->iss, c->rcv_nxt,
		     TCP_SYN | TCP_ACK, NULL, 0);
	c->syn_at = get_jiffies() + TCP_RTO_MIN;
	(void)dst;
}

void tcp_input(const u8 *pkt, u32 len, u32 src, u32 dst)
{
	const struct tcp_hdr *th = (const struct tcp_hdr *)pkt;
	struct tcp_conn *saved = cur;
	u16 dport;
	u16 sport;
	u8 flags;
	u32 seq;
	int matched = 0;
	int i;

	if (len < sizeof(*th))
		return;
	if (net_csum_pseudo(src, dst, IP_PROTO_TCP, pkt, len) != 0)
		return;
	dport = net_ntohs(th->dport);
	sport = net_ntohs(th->sport);
	flags = th->flags;
	seq = net_ntohl(th->seq);
	for (i = 0; i < TCP_MAX_CONNS; i++) {
		struct tcp_conn *c = &tcp_conns[i];

		if (c->state == TCP_STATE_IDLE || c->state == TCP_STATE_LISTEN ||
		    c->rip != src || c->lport != dport || c->rport != sport)
			continue;
		matched = 1;
		cur = c;
		tcp_input_conn(pkt, len, src, dst);
	}
	if (!matched && (flags & TCP_SYN) && !(flags & TCP_ACK)) {
		for (i = 0; i < TCP_MAX_CONNS; i++) {
			struct tcp_conn *c = &tcp_conns[i];

			if (c->state != TCP_STATE_LISTEN ||
			    c->lport != dport)
				continue;
			tcp_accept_syn(pkt, len, src, dst, seq, sport,
				       dport);
			break;
		}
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
		if (tcp_retransmit() < 0 || tcp_stream_retransmit() < 0)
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
	cur->peer_mss = TCP_MSS;
	cur->rcv_wscale = TCP_RCV_WSCALE;
	cur->rto_ms = TCP_RTO_MIN;
	cur->data_callback = callback;
	cur->data_callback_arg = arg;

	if (tcp_send_syn(ip, port, cur->lport, cur->snd_nxt, cur) < 0)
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
	cur->peer_mss = TCP_MSS;
	cur->rcv_wscale = TCP_RCV_WSCALE;
	cur->rto_ms = TCP_RTO_MIN;
	if (tcp_send_syn(ip, port, cur->lport, cur->snd_nxt, cur) < 0 ||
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
	u32 target;
	u64 deadline;

	if (id < 0 || id >= TCP_MAX_CONNS)
		return -1;
	cur = &tcp_conns[id];
	if (cur->state != TCP_STATE_ESTABLISHED || cur->shut_wr)
		return -1;
	target = cur->snd_nxt + len;
	deadline = get_jiffies() + 8000;
	while (cur->snd_una != target) {
		u32 mss = cur->peer_mss ? cur->peer_mss : TCP_MSS;
		u32 budget;

		if (cur->rst || cur->failed || get_jiffies() >= deadline)
			return -1;
		budget = cur->cwnd < cur->snd_wnd ? cur->cwnd : cur->snd_wnd;
		while (cur->snd_nxt != target &&
		       cur->unacked_count < TCP_MAX_UNACK &&
		       tcp_stream_inflight(cur) < budget) {
			u32 inflight = tcp_stream_inflight(cur);
			u32 allowed = budget - inflight;
			u32 remaining = target - cur->snd_nxt;
			u32 chunk = remaining < mss ? remaining : mss;
			struct tcp_seg *seg;

			if (chunk > allowed)
				chunk = allowed;
			if (!chunk)
				break;
			seg = &cur->unacked[(cur->unacked_head +
					     cur->unacked_count) % TCP_MAX_UNACK];
			seg->seq = cur->snd_nxt;
			seg->len = (u16)chunk;
			seg->flags = TCP_PSH | TCP_ACK;
			memcpy(seg->data, p, chunk);
			if (tcp_send_seg(cur->rip, cur->rport, cur->lport,
					 seg->seq, cur->rcv_nxt, seg->flags,
					 seg->data, chunk) < 0) {
				return -1;
			}
			if (!cur->unacked_count)
				cur->stream_at = get_jiffies() + cur->rto_ms;
			cur->unacked_count++;
			cur->snd_nxt += chunk;
			p += chunk;
			len -= chunk;
		}
		if (cur->snd_una == target)
			break;
		if (tcp_stream_retransmit() < 0)
			return -1;
		net_poll();
	}
	cur->dup_acks = 0;
	return 0;
}

int net_tcp_recv(int id, void *buf, u32 max, u32 timeout_ms)
{
	u64 deadline;
	u32 copy;

	if (id < 0 || id >= TCP_MAX_CONNS)
		return -1;
	cur = &tcp_conns[id];
	if (cur->shut_rd)
		return 0;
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

int net_tcp_listen(u16 port)
{
	int slot = -1;

	if (!net_ready() || !port)
		return -1;
	for (int i = 0; i < TCP_MAX_CONNS; i++) {
		if (tcp_conns[i].state == TCP_STATE_LISTEN &&
		    tcp_conns[i].lport == port)
			return -1;
	}
	for (int i = 0; i < TCP_MAX_CONNS; i++) {
		if (tcp_conns[i].state == TCP_STATE_IDLE) {
			slot = i;
			break;
		}
	}
	if (slot < 0)
		return -1;
	memset(&tcp_conns[slot], 0, sizeof(tcp_conns[slot]));
	tcp_conns[slot].state = TCP_STATE_LISTEN;
	tcp_conns[slot].lport = port;
	return slot;
}

int net_tcp_accept(int id, u32 timeout_ms)
{
	struct tcp_conn *listener;
	u64 deadline = timeout_ms ? get_jiffies() + timeout_ms : ~0ULL;

	if (id < 0 || id >= TCP_MAX_CONNS)
		return -1;
	listener = &tcp_conns[id];
	if (listener->state != TCP_STATE_LISTEN)
		return -1;
	for (;;) {
		u64 now = get_jiffies();

		for (int i = 0; i < TCP_MAX_CONNS; i++) {
			struct tcp_conn *c = &tcp_conns[i];

			if (c->state == TCP_STATE_ESTABLISHED &&
			    c->passive && !c->accepted && !c->synack &&
			    c->lport == listener->lport) {
				c->accepted = 1;
				return i;
			}
			if (c->state == TCP_STATE_ESTABLISHED &&
			    c->passive && c->synack &&
			    c->lport == listener->lport && now >= c->syn_at) {
				if (c->syn_retries >= TCP_MAX_RETRIES) {
					c->state = TCP_STATE_IDLE;
					continue;
				}
				c->syn_retries++;
				cur = c;
				tcp_send_seg(c->rip, c->rport, c->lport,
					     c->iss, c->rcv_nxt,
					     TCP_SYN | TCP_ACK, NULL, 0);
				c->syn_at = now + (TCP_RTO_MIN <<
						   c->syn_retries);
			}
		}
		if (now >= deadline)
			return -1;
		net_poll();
	}
}

int net_tcp_shutdown(int id, int how)
{
	struct tcp_conn *c;

	if (id < 0 || id >= TCP_MAX_CONNS || how < 0 || how > 2)
		return -1;
	c = &tcp_conns[id];
	if (c->state != TCP_STATE_ESTABLISHED)
		return -1;
	if (how == 0 || how == 2) {
		c->shut_rd = 1;
		c->rxlen = 0;
	}
	if ((how == 1 || how == 2) && !c->shut_wr) {
		if (!c->got_fin && !c->rst && !c->failed) {
			tcp_send_seg(c->rip, c->rport, c->lport, c->snd_nxt,
				     c->rcv_nxt, TCP_FIN | TCP_ACK, NULL, 0);
			c->snd_nxt++;
		}
		c->shut_wr = 1;
	}
	return 0;
}

void net_tcp_close(int id)
{
	u64 deadline;

	if (id < 0 || id >= TCP_MAX_CONNS)
		return;
	cur = &tcp_conns[id];
	if (cur->state == TCP_STATE_ESTABLISHED && !cur->rst &&
	    !cur->failed && !cur->shut_wr) {
		tcp_send_seg(cur->rip, cur->rport, cur->lport, cur->snd_nxt,
			     cur->rcv_nxt, TCP_FIN | TCP_ACK, NULL, 0);
		cur->snd_nxt++;
		deadline = get_jiffies() + 300;
		(void)tcp_wait(deadline, NULL);
	}
	cur->state = TCP_STATE_IDLE;
}

int net_tcp_poll(int id)
{
	struct tcp_conn *c;
	int events = 0;

	if (id < 0 || id >= TCP_MAX_CONNS)
		return -1;
	c = &tcp_conns[id];
	if (c->state == TCP_STATE_LISTEN) {
		for (int i = 0; i < TCP_MAX_CONNS; i++) {
			struct tcp_conn *a = &tcp_conns[i];

			if (a->state == TCP_STATE_ESTABLISHED && a->passive &&
			    !a->accepted && !a->synack &&
			    a->lport == c->lport)
				return 1;
		}
		return 0;
	}
	if (c->state == TCP_STATE_ESTABLISHED)
		events |= 2;
	if (c->rxlen > 0 || c->got_fin || c->rst || c->failed)
		events |= 1;
	if (c->rst || c->failed)
		events |= 4;
	return events;
}
