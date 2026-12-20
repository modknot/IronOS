/* SPDX-License-Identifier: GPL-2.0 */
/*
 * TLS 1.2 client: ECDHE_X25519 + RSA PKCS#1 v1.5 signatures +
 * AES-128-GCM-SHA256, with X.509 chain validation in net/tls-cert.c.
 * One connection is active at a time; all buffers are static because the
 * kernel stack is small.
 */

#include <ironos/io/crypto.h>
#include <ironos/io/print.h>
#include <ironos/io/time.h>
#include <ironos/io/crypto.h>
#include <ironos/io/crypto.h>
#include <ironos/io/crypto.h>
#include <ironos/io/string.h>
#include <ironos/io/time.h>
#include <ironos/io/crypto.h>
#include <ironos/io/crypto.h>
#include <ironos/io/net.h>

#define TLS_VERSION 0x0303
#define TLS_MAX_RECORD 18432
#define TLS_HS_MAX 24576
#define TLS_APP_MAX (16384 + 64)

struct tls_state {
	int tcp;
	int ready;
	int recv_enc;
	int send_enc;
	u64 send_seq;
	u64 recv_seq;
	u8 client_random[32];
	u8 server_random[32];
	u8 master[48];
	u8 client_key[16];
	u8 server_key[16];
	u8 client_iv[4];
	u8 server_iv[4];
	u8 leaf_mod[512];
	struct iron_sha256_ctx transcript;
	struct iron_sha256_ctx hs_hash;
	u8 hs_buf[TLS_HS_MAX];
	u32 hs_len;
	u8 rec_buf[TLS_MAX_RECORD];
	u8 out_buf[TLS_MAX_RECORD + 128];
	u8 app_buf[TLS_APP_MAX];
	u32 app_len;
	u32 app_pos;
};

static struct tls_state tls;
static u32 rng_counter;

static void wr16(u8 *p, u16 v)
{
	p[0] = (u8)(v >> 8);
	p[1] = (u8)v;
}

static void wr24(u8 *p, u32 v)
{
	p[0] = (u8)(v >> 16);
	p[1] = (u8)(v >> 8);
	p[2] = (u8)v;
}

static u32 rd24(const u8 *p)
{
	return ((u32)p[0] << 16) | ((u32)p[1] << 8) | p[2];
}

static u16 rd16(const u8 *p)
{
	return (u16)(((u16)p[0] << 8) | p[1]);
}

static int tls_fail(const char *why)
{
	io_print("tls: %s\n", why);
	if (tls.tcp >= 0)
		net_tcp_close(tls.tcp);
	tls.tcp = -1;
	tls.ready = 0;
	return -1;
}

static void random_bytes(u8 *out, u32 len)
{
	u32 a, b, c, d;
	int have_rdrand = 0;

	__asm__ volatile("cpuid" : "=a"(a), "=b"(b), "=c"(c), "=d"(d)
			 : "a"(1), "c"(0));
	have_rdrand = (c >> 30) & 1;
	for (u32 i = 0; i < len;) {
		u64 v = 0;
		int ok = 0;

		if (have_rdrand) {
			u32 lo = 0, hi = 0;
			u8 c1 = 0;
			__asm__ volatile("rdrand %0; setc %1"
					 : "=r"(lo), "=qm"(c1));
			if (c1) {
				__asm__ volatile("rdrand %0; setc %1"
						 : "=r"(hi), "=qm"(c1));
				v = ((u64)hi << 32) | lo;
				ok = c1;
			}
		}
		if (!ok) {
			struct iron_sha256_ctx ctx;
			u8 digest[32];
			struct io_rtc rt;
			u64 j = io_jiffies();
			u32 ctr = ++rng_counter;
			u64 stack_addr = (u64)&ctx;

			memset(&rt, 0, sizeof(rt));
			io_rtc_read(&rt);
			iron_sha256_init(&ctx);
			iron_sha256_update(&ctx, &rt, sizeof(rt));
			iron_sha256_update(&ctx, &j, sizeof(j));
			iron_sha256_update(&ctx, &ctr, sizeof(ctr));
			iron_sha256_update(&ctx, &stack_addr, sizeof(stack_addr));
			iron_sha256_final(&ctx, digest);
			memcpy(&v, digest, 8);
		}
		u32 chunk = len - i < 8 ? len - i : 8;

		memcpy(out + i, &v, chunk);
		i += chunk;
	}
}

static void hmac_sha256(const u8 *key, u32 key_len, const u8 *d1, u32 l1,
			const u8 *d2, u32 l2, u8 out[32])
{
	u8 k[64], pad[64];
	struct iron_sha256_ctx ctx;

	memset(k, 0, sizeof(k));
	if (key_len > 64) {
		iron_sha256_init(&ctx);
		iron_sha256_update(&ctx, key, key_len);
		iron_sha256_final(&ctx, k);
	} else {
		memcpy(k, key, key_len);
	}
	for (int i = 0; i < 64; i++)
		pad[i] = k[i] ^ 0x36;
	iron_sha256_init(&ctx);
	iron_sha256_update(&ctx, pad, 64);
	if (l1)
		iron_sha256_update(&ctx, d1, l1);
	if (l2)
		iron_sha256_update(&ctx, d2, l2);
	iron_sha256_final(&ctx, out);
	for (int i = 0; i < 64; i++)
		pad[i] = k[i] ^ 0x5c;
	iron_sha256_init(&ctx);
	iron_sha256_update(&ctx, pad, 64);
	iron_sha256_update(&ctx, out, 32);
	iron_sha256_final(&ctx, out);
}

static void tls_prf(const u8 *secret, u32 secret_len, const char *label,
		    const u8 *seed, u32 seed_len, u8 *out, u32 out_len)
{
	u8 label_seed[128];
	u8 a[32], block[32];
	u32 label_len = 0;
	u32 done = 0;
	u32 sl;

	while (label[label_len])
		label_len++;
	memcpy(label_seed, label, label_len);
	memcpy(label_seed + label_len, seed, seed_len);
	sl = label_len + seed_len;
	hmac_sha256(secret, secret_len, label_seed, sl, NULL, 0, a);
	while (done < out_len) {
		u32 chunk;
		u32 need = out_len - done;

		hmac_sha256(secret, secret_len, a, 32, label_seed, sl, block);
		chunk = need < 32 ? need : 32;
		memcpy(out + done, block, chunk);
		done += chunk;
		hmac_sha256(secret, secret_len, a, 32, NULL, 0, a);
	}
}

static int tcp_read_full(void *buf, u32 len, u32 timeout_ms)
{
	u8 *p = buf;

	while (len) {
		int n = net_tcp_recv(tls.tcp, p, len, timeout_ms);

		if (n <= 0)
			return -1;
		p += n;
		len -= (u32)n;
	}
	return 0;
}

static int sent_full(const void *buf, u32 len)
{
	if (net_tcp_send(tls.tcp, buf, len) < 0)
		return -1;
	return 0;
}

static int tls_record_read_raw(u8 *type, u8 *payload, u32 *len, u32 timeout_ms)
{
	u8 hdr[5];
	u32 plen;

	if (tcp_read_full(hdr, 5, timeout_ms) < 0)
		return -1;
	*type = hdr[0];
	if (hdr[1] != 0x03 || hdr[2] > 0x03) {
		io_print("tls: bad record version %02x%02x\n", hdr[1], hdr[2]);
		return -1;
	}
	plen = rd16(hdr + 3);
	if (!plen || plen > TLS_MAX_RECORD)
		return -1;
	if (tcp_read_full(payload, plen, timeout_ms) < 0)
		return -1;
	*len = plen;
	return 0;
}

static int tls_record_read(u8 *type, u8 *out, u32 *out_len, u32 timeout_ms)
{
	u8 enc_type;
	u32 plen;

	if (tls_record_read_raw(&enc_type, tls.rec_buf, &plen, timeout_ms) < 0)
		return -1;
	if (!tls.recv_enc) {
		*type = enc_type;
		memcpy(out, tls.rec_buf, plen);
		*out_len = plen;
		return 0;
	}
	if (plen < 8 + 16 || plen > TLS_MAX_RECORD) {
		io_print("tls: short encrypted record\n");
		return -1;
	}
	u32 clen = plen - 8 - 16;
	u8 nonce[12], aad[13];

	memcpy(nonce, tls.server_iv, 4);
	memcpy(nonce + 4, tls.rec_buf, 8);
	for (int i = 0; i < 8; i++)
		aad[7 - i] = (u8)(tls.recv_seq >> (i * 8));
	aad[8] = enc_type;
	aad[9] = 0x03;
	aad[10] = 0x03;
	wr16(aad + 11, (u16)clen);
	if (iron_gcm_decrypt(tls.server_key, nonce, aad, 13,
			     tls.rec_buf + 8, clen, out,
			     tls.rec_buf + 8 + clen) < 0) {
		io_print("tls: record authentication failed\n");
		return -1;
	}
	tls.recv_seq++;
	*type = enc_type;
	*out_len = clen;
	return 0;
}

static int tls_record_send(u8 type, const u8 *data, u32 len)
{
	u8 *out = tls.out_buf;

	if (len > 16384)
		return -1;
	if (!tls.send_enc) {
		out[0] = type;
		out[1] = 0x03;
		out[2] = 0x03;
		wr16(out + 3, (u16)len);
		memcpy(out + 5, data, len);
		return sent_full(out, 5 + len);
	}
	u8 nonce[12], aad[13];
	u32 body_len = 8 + len + 16;

	out[0] = type;
	out[1] = 0x03;
	out[2] = 0x03;
	wr16(out + 3, (u16)body_len);
	for (int i = 0; i < 8; i++) {
		out[5 + i] = (u8)(tls.send_seq >> ((7 - i) * 8));
		nonce[i + 4] = out[5 + i];
	}
	memcpy(nonce, tls.client_iv, 4);
	for (int i = 0; i < 8; i++)
		aad[7 - i] = (u8)(tls.send_seq >> (i * 8));
	aad[8] = type;
	aad[9] = 0x03;
	aad[10] = 0x03;
	wr16(aad + 11, (u16)len);
	iron_gcm_encrypt(tls.client_key, nonce, aad, 13, data, len,
			 out + 13, out + 13 + len);
	tls.send_seq++;
	return sent_full(out, 5 + body_len);
}

static void transcript_add(const u8 *hs, u32 len)
{
	iron_sha256_update(&tls.transcript, hs, len);
}

static int tls_send_handshake(u8 type, const u8 *body, u32 len)
{
	u8 hdr[4];

	hdr[0] = type;
	wr24(hdr + 1, len);
	transcript_add(hdr, 4);
	transcript_add(body, len);
	if (len <= 16384 - 4) {
		memcpy(tls.rec_buf, hdr, 4);
		memcpy(tls.rec_buf + 4, body, len);
		return tls_record_send(22, tls.rec_buf, len + 4);
	}
	if (tls_record_send(22, hdr, 4) < 0)
		return -1;
	return tls_record_send(22, body, len);
}

static void transcript_hash(u8 out[32])
{
	struct iron_sha256_ctx copy = tls.transcript;

	iron_sha256_final(&copy, out);
}

/* Read next handshake message into msg (body only) and return its type. */
static int tls_handshake_next(u8 *msg, u32 max, u32 *msg_len)
{
	for (;;) {
		if (tls.hs_len >= 4) {
			u32 body_len = rd24(tls.hs_buf + 1);
			u32 total = body_len + 4;

			if (total > TLS_HS_MAX)
				return -1;
			if (tls.hs_len >= total) {
				u8 type = tls.hs_buf[0];

				if (body_len > max)
					return -1;
				memcpy(msg, tls.hs_buf + 4, body_len);
				*msg_len = body_len;
				transcript_add(tls.hs_buf, total);
				if (tls.hs_len > total)
					memmove(tls.hs_buf, tls.hs_buf + total,
						tls.hs_len - total);
				tls.hs_len -= total;
				return type;
			}
		}
		u8 type;
		u32 len;

		if (tls_record_read(&type, tls.rec_buf, &len, 8000) < 0)
			return -1;
		if (type != 22)
			return -1;
		if (tls.hs_len + len > TLS_HS_MAX)
			return -1;
		memcpy(tls.hs_buf + tls.hs_len, tls.rec_buf, len);
		tls.hs_len += len;
	}
}

static int build_client_hello(u8 *body, u32 max, const char *host)
{
	u32 off = 0;
	u32 ext_off, ext_start;
	u32 host_len = 0;

	while (host[host_len])
		host_len++;
	if (host_len > 253 || 64 + host_len * 2 > max)
		return -1;
	wr16(body + off, TLS_VERSION); off += 2;
	memcpy(body + off, tls.client_random, 32); off += 32;
	body[off++] = 0;			/* session id length */
	wr16(body + off, 2); off += 2;		/* cipher suites */
	wr16(body + off, 0xc02f); off += 2;	/* ECDHE_RSA_AES128_GCM_SHA256 */
	body[off++] = 1;
	body[off++] = 0;			/* null compression */
	ext_off = off;
	wr16(body + off, 0); off += 2;
	ext_start = off;

	/* server_name */
	wr16(body + off, 0x0000); off += 2;
	wr16(body + off, (u16)(host_len + 5)); off += 2;
	wr16(body + off, (u16)(host_len + 3)); off += 2;
	body[off++] = 0;
	wr16(body + off, (u16)host_len); off += 2;
	memcpy(body + off, host, host_len); off += host_len;

	/* supported_groups: x25519 */
	wr16(body + off, 0x000a); off += 2;
	wr16(body + off, 4); off += 2;
	wr16(body + off, 2); off += 2;
	wr16(body + off, 0x001d); off += 2;

	/* ec_point_formats: uncompressed */
	wr16(body + off, 0x000b); off += 2;
	wr16(body + off, 2); off += 2;
	body[off++] = 1;
	body[off++] = 0;

	/* signature_algorithms: RSA PKCS#1 SHA-256 / SHA-384 */
	wr16(body + off, 0x000d); off += 2;
	wr16(body + off, 6); off += 2;
	wr16(body + off, 4); off += 2;
	wr16(body + off, 0x0401); off += 2;
	wr16(body + off, 0x0501); off += 2;

	wr16(body + ext_off, (u16)(off - ext_start));
	return (int)off;
}

static int parse_server_hello(const u8 *body, u32 len)
{
	u32 off = 0;
	u32 sid_len;

	if (len < 38)
		return -1;
	if (rd16(body + off) != TLS_VERSION)
		return -1;
	off += 2;
	memcpy(tls.server_random, body + off, 32);
	off += 32;
	sid_len = body[off++];
	if (off + sid_len + 3 > len)
		return -1;
	off += sid_len;
	if (rd16(body + off) != 0xc02f) {
		io_print("tls: server chose cipher %04x\n", rd16(body + off));
		return -1;
	}
	off += 2;
	if (body[off++] != 0)
		return -1;
	/* Ignore remaining extensions. */
	return 0;
}

static int parse_certificate(const u8 *body, u32 len, const char *host,
			     struct tls_rsa_key *leaf)
{
	u32 total;

	if (len < 6)
		return -1;
	total = rd24(body);
	if (total + 3 != len)
		return -1;
	if (tls_verify_cert_chain(body + 3, total, host, leaf) < 0)
		return -1;
	return 0;
}

static int parse_ske(const u8 *body, u32 len, const struct tls_rsa_key *leaf,
		     u8 server_pub[32])
{
	u32 sig_alg, sig_len, sig_off;
	u8 signed_data[32 + 32 + 36];
	u8 digest[48];
	u32 dlen = 32;
	unsigned int alg = 0;

	if (len < 40)
		return -1;
	if (body[0] != 3 || rd16(body + 1) != 0x001d || body[3] != 32)
		return -1;
	memcpy(server_pub, body + 4, 32);
	sig_off = 36;
	sig_alg = rd16(body + sig_off);
	sig_len = rd16(body + sig_off + 2);
	if (sig_off + 4 + sig_len != len)
		return -1;
	if (sig_alg == 0x0401) {
		struct iron_sha256_ctx ctx;

		alg = 0;
		iron_sha256_init(&ctx);
		iron_sha256_update(&ctx, tls.client_random, 32);
		iron_sha256_update(&ctx, tls.server_random, 32);
		iron_sha256_update(&ctx, body, 36);
		iron_sha256_final(&ctx, digest);
		dlen = 32;
	} else if (sig_alg == 0x0501) {
		struct iron_sha512_ctx ctx;

		alg = 1;
		iron_sha384_init(&ctx);
		iron_sha512_update(&ctx, tls.client_random, 32);
		iron_sha512_update(&ctx, tls.server_random, 32);
		iron_sha512_update(&ctx, body, 36);
		iron_sha384_final(&ctx, digest);
		dlen = 48;
	} else {
		io_print("tls: unsupported server signature %04x\n", sig_alg);
		return -1;
	}
	(void)signed_data;
	return iron_rsa_verify(leaf->mod, leaf->mod_len, leaf->exponent,
			       alg, digest, dlen, body + sig_off + 4, sig_len);
}

static int derive_keys(const u8 premaster[32], u8 client_pub[32])
{
	u8 seed[64], keyblock[40];
	u8 finished[12];
	struct iron_sha256_ctx copy;

	memcpy(seed, tls.client_random, 32);
	memcpy(seed + 32, tls.server_random, 32);
	/* master secret is computed with client||server random order too. */
	tls_prf(premaster, 32, "master secret", seed, 64, tls.master, 48);
	memcpy(seed, tls.server_random, 32);
	memcpy(seed + 32, tls.client_random, 32);
	tls_prf(tls.master, 48, "key expansion", seed, 64, keyblock, 40);
	memcpy(tls.client_key, keyblock, 16);
	memcpy(tls.server_key, keyblock + 16, 16);
	memcpy(tls.client_iv, keyblock + 32, 4);
	memcpy(tls.server_iv, keyblock + 36, 4);
	(void)client_pub;
	(void)finished;
	(void)copy;
	return 0;
}

int tls_connect(const char *hostname, u32 ip, u16 port, u32 timeout_ms)
{
	u8 body[1024];
	static u8 msg[TLS_HS_MAX];
	u8 server_pub[32];
	u8 client_priv[32], client_pub[32], premaster[32];
	struct tls_rsa_key leaf;
	int n, type;
	u32 len;

	memset(&tls, 0, sizeof(tls));
	tls.tcp = -1;
	tls.tcp = net_tcp_open(ip, port, timeout_ms ? timeout_ms : 5000);
	if (tls.tcp < 0) {
		io_print("tls: TCP connect failed\n");
		return -1;
	}
	iron_sha256_init(&tls.transcript);
	random_bytes(tls.client_random, 32);
	n = build_client_hello(body, sizeof(body), hostname);
	if (n < 0)
		return tls_fail("cannot build ClientHello");
	if (tls_send_handshake(1, body, (u32)n) < 0)
		return tls_fail("sending ClientHello failed");

	/* ServerHello */
	type = tls_handshake_next(msg, sizeof(msg), &len);
	if (type != 2)
		return tls_fail("expected ServerHello");
	if (parse_server_hello(msg, len) < 0)
		return tls_fail("ServerHello not usable");

	/* Certificate */
	type = tls_handshake_next(msg, sizeof(msg), &len);
	if (type != 11)
		return tls_fail("expected Certificate");
	if (parse_certificate(msg, len, hostname, &leaf) < 0)
		return tls_fail("certificate verification failed");
	if (leaf.mod_len > sizeof(tls.leaf_mod))
		return tls_fail("certificate key too large");
	memcpy(tls.leaf_mod, leaf.mod, leaf.mod_len);
	leaf.mod = tls.leaf_mod;

	/* ServerKeyExchange */
	type = tls_handshake_next(msg, sizeof(msg), &len);
	if (type != 12)
		return tls_fail("expected ServerKeyExchange");
	if (parse_ske(msg, len, &leaf, server_pub) < 0)
		return tls_fail("ServerKeyExchange signature invalid");

	/* ServerHelloDone */
	type = tls_handshake_next(msg, sizeof(msg), &len);
	if (type != 14)
		return tls_fail("expected ServerHelloDone");

	random_bytes(client_priv, 32);
	iron_x25519_base(client_pub, client_priv);
	iron_x25519_scalarmult(premaster, client_priv, server_pub);
	{
		u8 nonzero = 0;

		for (int i = 0; i < 32; i++)
			nonzero |= premaster[i];
		if (!nonzero)
			return tls_fail("degenerate ECDHE shared secret");
	}
	derive_keys(premaster, client_pub);

	/* ClientKeyExchange */
	body[0] = 32;
	memcpy(body + 1, client_pub, 32);
	if (tls_send_handshake(16, body, 33) < 0)
		return tls_fail("sending ClientKeyExchange failed");

	/* Client Finished */
	{
		u8 verify[12], seed[32];
		struct iron_sha256_ctx copy;

		copy = tls.transcript;
		iron_sha256_final(&copy, seed);
		tls_prf(tls.master, 48, "client finished", seed, 32, verify, 12);
		u8 hdr[4] = { 20, 0, 0, 12 };

		transcript_add(hdr, 4);
		transcript_add(verify, 12);

		u8 ccs[1] = { 1 };

		if (tls_record_send(20, ccs, 1) < 0)
			return tls_fail("sending ChangeCipherSpec failed");
		tls.send_enc = 1;
		tls.send_seq = 0;
		u8 rec[16];

		memcpy(rec, hdr, 4);
		memcpy(rec + 4, verify, 12);
		if (tls_record_send(22, rec, 16) < 0)
			return tls_fail("sending client Finished failed");
	}

	/* Server ChangeCipherSpec */
	{
		u8 ctype;
		u32 clen;
		u8 cbuf[8];

		if (tls_record_read(&ctype, cbuf, &clen, 8000) < 0)
			return tls_fail("server ChangeCipherSpec missing");
		if (ctype != 20 || clen != 1 || cbuf[0] != 1)
			return tls_fail("bad ChangeCipherSpec");
		tls.recv_enc = 1;
		tls.recv_seq = 0;
	}

	/* Server Finished */
	{
		u8 verify[12], seed[32], expected[12];
		struct iron_sha256_ctx copy;
		u8 stype;
		u32 slen;

		if (tls_record_read(&stype, tls.rec_buf, &slen, 8000) < 0)
			return tls_fail("server Finished missing");
		if (stype != 22 || slen != 16 || tls.rec_buf[0] != 20 ||
		    rd24(tls.rec_buf + 1) != 12)
			return tls_fail("bad server Finished");
		memcpy(verify, tls.rec_buf + 4, 12);
		copy = tls.transcript;
		iron_sha256_final(&copy, seed);
		tls_prf(tls.master, 48, "server finished", seed, 32,
			expected, 12);
		if (memcmp(verify, expected, 12) != 0)
			return tls_fail("server Finished verification failed");
		transcript_add(tls.rec_buf, 16);
	}
	tls.ready = 1;
	io_print("tls: connected to %s (TLS 1.2 ECDHE-RSA-AES128-GCM-SHA256)\n",
	       hostname);
	return 0;
}

int tls_write(const void *data, u32 len)
{
	const u8 *p = data;

	if (!tls.ready)
		return -1;
	while (len) {
		u32 chunk = len > 16384 ? 16384 : len;

		if (tls_record_send(23, p, chunk) < 0)
			return -1;
		p += chunk;
		len -= chunk;
	}
	return 0;
}

int tls_read(void *buf, u32 max, u32 timeout_ms)
{
	u8 *out = buf;

	if (!tls.ready)
		return -1;
	if (tls.app_pos < tls.app_len) {
		u32 copy = tls.app_len - tls.app_pos;

		if (copy > max)
			copy = max;
		memcpy(out, tls.app_buf + tls.app_pos, copy);
		tls.app_pos += copy;
		return (int)copy;
	}
	for (;;) {
		u8 type;
		u32 len;

		if (tls_record_read(&type, tls.app_buf, &len, timeout_ms) < 0)
			return -1;
		if (type == 21) {
			io_print("tls: server alert\n");
			return -1;
		}
		if (type == 22)
			continue;
		if (type != 23)
			return -1;
		tls.app_len = len;
		tls.app_pos = 0;
		if (!len)
			continue;
		u32 copy = len > max ? max : len;

		memcpy(out, tls.app_buf, copy);
		tls.app_pos = copy;
		return (int)copy;
	}
}

void tls_close(void)
{
	if (tls.tcp >= 0)
		net_tcp_close(tls.tcp);
	tls.tcp = -1;
	tls.ready = 0;
}