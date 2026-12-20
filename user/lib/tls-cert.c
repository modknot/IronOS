/* SPDX-License-Identifier: GPL-2.0 */
/*
 * X.509 DER parsing, RSA PKCS#1 v1.5 chain validation against the embedded
 * trust store, validity window checks and dNSName SAN matching.
 */

#include <ironos/io/time.h>
#include <ironos/io/print.h>
#include <ironos/io/crypto.h>
#include <ironos/io/crypto.h>
#include <ironos/io/crypto.h>
#include <ironos/io/string.h>
#include <ironos/io/crypto.h>

#define MAX_CHAIN 8

struct der_val {
	const u8 *raw;
	u32 raw_len;
	const u8 *val;
	u32 len;
	u8 tag;
};

static int der_read(const u8 **p, const u8 *end, struct der_val *out)
{
	const u8 *start = *p;
	const u8 *q = *p;
	u8 tag;
	u32 len;
	u32 nbytes;

	if (q >= end)
		return -1;
	tag = *q++;
	if (q >= end)
		return -1;
	if (*q < 0x80) {
		len = *q++;
	} else {
		nbytes = *q++ & 0x7f;
		if (!nbytes || nbytes > 4 || q + nbytes > end)
			return -1;
		len = 0;
		for (u32 i = 0; i < nbytes; i++)
			len = (len << 8) | *q++;
	}
	if (q + len > end)
		return -1;
	out->raw = start;
	out->raw_len = (u32)(q + len - start);
	out->val = q;
	out->len = len;
	out->tag = tag;
	*p = q + len;
	return 0;
}

static int oid_eq(const struct der_val *v, const u8 *oid, u32 len)
{
	return v->tag == 0x06 && v->len == len && !memcmp(v->val, oid, len);
}

static u32 be_u32(const u8 *p, u32 len)
{
	u32 v = 0;

	for (u32 i = 0; i < len; i++)
		v = (v << 8) | p[i];
	return v;
}

static int parse_alg(const struct der_val *seq, const u8 **oid, u32 *olen)
{
	const u8 *p = seq->val, *end = seq->val + seq->len;
	struct der_val v;

	if (seq->tag != 0x30 || der_read(&p, end, &v) < 0 || v.tag != 0x06)
		return -1;
	*oid = v.val;
	*olen = v.len;
	return 0;
}

static int alg_from_oid(const u8 *oid, u32 len)
{
	static const u8 o256[] = { 0x2a,0x86,0x48,0x86,0xf7,0x0d,0x01,0x01,0x0b };
	static const u8 o384[] = { 0x2a,0x86,0x48,0x86,0xf7,0x0d,0x01,0x01,0x0c };
	static const u8 o512[] = { 0x2a,0x86,0x48,0x86,0xf7,0x0d,0x01,0x01,0x0d };

	if (len == sizeof(o256) && !memcmp(oid, o256, len))
		return 0;
	if (len == sizeof(o384) && !memcmp(oid, o384, len))
		return 1;
	if (len == sizeof(o512) && !memcmp(oid, o512, len))
		return 2;
	return -1;
}

static int is_rsa_oid(const u8 *oid, u32 len)
{
	static const u8 rsa[] = { 0x2a,0x86,0x48,0x86,0xf7,0x0d,0x01,0x01,0x01 };

	return len == sizeof(rsa) && !memcmp(oid, rsa, len);
}

static int parse_time(const struct der_val *v, u64 *stamp)
{
	char digits[16];
	u32 ndig;
	int idx = 0;

	if (v->tag == 0x17 && v->len == 13) {
		ndig = 12;
		digits[idx++] = '2';
		digits[idx++] = '0';
		for (u32 i = 0; i < ndig; i++)
			digits[idx++] = (char)v->val[i];
	} else if (v->tag == 0x18 && v->len == 15) {
		for (int i = 0; i < 14; i++)
			digits[idx++] = (char)v->val[i];
	} else {
		return -1;
	}
	u64 value = 0;

	for (int i = 0; i < idx; i++) {
		if (digits[i] < '0' || digits[i] > '9')
			return -1;
		value = value * 10 + (u64)(digits[i] - '0');
	}
	*stamp = value;
	return 0;
}

struct cert_info {
	const u8 *der;
	u32 der_len;
	const u8 *tbs;
	u32 tbs_len;
	const u8 *issuer;
	u32 issuer_len;
	const u8 *subject;
	u32 subject_len;
	unsigned int sig_alg;
	const u8 *sig;
	u32 sig_len;
	const u8 *mod;
	u32 mod_len;
	u32 exponent;
	int rsa;
	int is_ca;
	const u8 *san;
	u32 san_len;
	u64 not_before;
	u64 not_after;
	int has_time;
};

static int cert_parse(const u8 *der, u32 der_len, struct cert_info *ci)
{
	const u8 *p = der, *end = der + der_len;
	struct der_val outer, tbs, sigalg, sigval, v, spki, spare;
	const u8 *oid;
	u32 olen;
	int seen_subject = 0, seen_spki = 0;
	const u8 *q, *qend;

	memset(ci, 0, sizeof(*ci));
	ci->der = der;
	ci->der_len = der_len;
	if (der_read(&p, end, &outer) < 0 || outer.tag != 0x30 ||
	    p != end)
		return -1;
	p = outer.val;
	end = outer.val + outer.len;
	if (der_read(&p, end, &tbs) < 0 || tbs.tag != 0x30)
		return -1;
	ci->tbs = tbs.raw;
	ci->tbs_len = tbs.raw_len;
	if (der_read(&p, end, &sigalg) < 0 || der_read(&p, end, &sigval) < 0)
		return -1;
	if (sigval.tag != 0x03 || sigval.len < 2 || sigval.val[0] != 0)
		return -1;
	ci->sig = sigval.val + 1;
	ci->sig_len = sigval.len - 1;
	if (parse_alg(&sigalg, &oid, &olen) < 0)
		return -1;
	ci->sig_alg = (unsigned int)-1;
	if (alg_from_oid(oid, olen) >= 0)
		ci->sig_alg = (unsigned int)alg_from_oid(oid, olen);

	q = tbs.val;
	qend = tbs.val + tbs.len;
	if (der_read(&q, qend, &v) < 0)
		return -1;
	if (v.tag == 0xa0) {
		if (der_read(&q, qend, &v) < 0)
			return -1;
	}
	if (v.tag != 0x02)		/* serialNumber */
		return -1;
	if (der_read(&q, qend, &v) < 0 || v.tag != 0x30) /* tbs sig alg */
		return -1;
	if (der_read(&q, qend, &v) < 0 || v.tag != 0x30)
		return -1;
	ci->issuer = v.raw;
	ci->issuer_len = v.raw_len;
	if (der_read(&q, qend, &v) < 0 || v.tag != 0x30)
		return -1;
	{
		const u8 *vp = v.val, *vend = v.val + v.len;
		struct der_val t1, t2;

		if (der_read(&vp, vend, &t1) < 0 || der_read(&vp, vend, &t2) < 0)
			return -1;
		if (parse_time(&t1, &ci->not_before) == 0 &&
		    parse_time(&t2, &ci->not_after) == 0)
			ci->has_time = 1;
	}
	if (der_read(&q, qend, &v) < 0 || v.tag != 0x30)
		return -1;
	ci->subject = v.raw;
	ci->subject_len = v.raw_len;
	seen_subject = 1;
	if (der_read(&q, qend, &spki) < 0 || spki.tag != 0x30)
		return -1;
	seen_spki = 1;
	/* subjectPublicKeyInfo */
	{
		const u8 *sp = spki.val, *send = spki.val + spki.len;
		const u8 *bp, *kp, *ep;
		struct der_val alg, bits, keyseq, mod, exp;

		if (der_read(&sp, send, &alg) < 0 || alg.tag != 0x30 ||
		    der_read(&sp, send, &bits) < 0 || bits.tag != 0x03 ||
		    bits.len < 2 || bits.val[0] != 0)
			return -1;
		bp = bits.val + 1;
		ep = bits.val + bits.len;
		if (parse_alg(&alg, &oid, &olen) == 0 && is_rsa_oid(oid, olen) &&
		    der_read(&bp, ep, &keyseq) == 0 && keyseq.tag == 0x30) {
			kp = keyseq.val;
			ep = keyseq.val + keyseq.len;
			if (der_read(&kp, ep, &mod) == 0 && mod.tag == 0x02 &&
			    der_read(&kp, ep, &exp) == 0 && exp.tag == 0x02) {
				const u8 *mb = mod.val;
				u32 ml = mod.len;

				while (ml > 1 && mb[0] == 0) {
					mb++;
					ml--;
				}
				if (ml > 0 && ml <= 512 && exp.len >= 1 &&
				    exp.len <= 4) {
					ci->mod = mb;
					ci->mod_len = ml;
					ci->exponent = be_u32(exp.val, exp.len);
					ci->rsa = 1;
				}
			}
		}
	}
	/* Extensions [3] EXPLICIT Extensions. */
	while (q < qend) {
		if (der_read(&q, qend, &v) < 0)
			return -1;
		if (v.tag != 0xa3)
			continue;
		const u8 *ep = v.val, *eend = v.val + v.len;
		struct der_val exts, ext;

		if (der_read(&ep, eend, &exts) < 0 || exts.tag != 0x30)
			continue;
		const u8 *xp = exts.val, *xend = exts.val + exts.len;

		while (xp < xend) {
			const u8 *ap = xp;
			struct der_val eoid, eval, crit;
			u8 cbuf = 0;

			if (der_read(&xp, xend, &ext) < 0 || ext.tag != 0x30)
				break;
			ap = ext.val;
			if (der_read(&ap, ext.val + ext.len, &eoid) < 0 ||
			    eoid.tag != 0x06)
				continue;
			if (ap < ext.val + ext.len && *ap == 0x01) {
				if (der_read(&ap, ext.val + ext.len, &crit) < 0)
					continue;
				cbuf = crit.len ? crit.val[0] : 0;
			}
			if (der_read(&ap, ext.val + ext.len, &eval) < 0 ||
			    eval.tag != 0x04)
				continue;
			static const u8 o_san[] = { 0x55,0x1d,0x11 };
			static const u8 o_basic[] = { 0x55,0x1d,0x13 };
			if (eoid.len == sizeof(o_san) &&
			    !memcmp(eoid.val, o_san, sizeof(o_san))) {
				ci->san = eval.val;
				ci->san_len = eval.len;
			} else if (eoid.len == sizeof(o_basic) &&
				   !memcmp(eoid.val, o_basic, sizeof(o_basic))) {
				const u8 *bp = eval.val;
				struct der_val bc;

				if (der_read(&bp, eval.val + eval.len, &bc) == 0 &&
				    bc.tag == 0x30 && bc.len >= 3 &&
				    bc.val[0] == 0x01 && bc.val[1] == 0x01 &&
				    bc.val[2] != 0)
					ci->is_ca = 1;
			}
			(void)spare;
			(void)cbuf;
		}
	}
	if (!seen_subject || !seen_spki)
		return -1;
	return 0;
}

static int ascii_case_eq(const char *a, const char *b, u32 n)
{
	for (u32 i = 0; i < n; i++) {
		char x = a[i], y = b[i];

		if (x >= 'A' && x <= 'Z')
			x = (char)(x - 'A' + 'a');
		if (y >= 'A' && y <= 'Z')
			y = (char)(y - 'A' + 'a');
		if (x != y)
			return 0;
	}
	return 1;
}

static int hostname_match(const struct cert_info *ci, const char *host)
{
	const u8 *p, *end;
	struct der_val names;

	if (!ci->san)
		return 0;
	p = ci->san;
	end = ci->san + ci->san_len;
	if (der_read(&p, end, &names) < 0 || names.tag != 0x30)
		return 0;
	p = names.val;
	end = names.val + names.len;
	size_t hlen = strlen(host);

	while (p < end) {
		struct der_val n;

		if (der_read(&p, end, &n) < 0)
			return 0;
		if (n.tag == 0x82) {
			const char *name = (const char *)n.val;
			u32 nlen = n.len;

			if (nlen == hlen && ascii_case_eq(name, host, hlen))
				return 1;
			if (nlen > 2 && name[0] == '*' && name[1] == '.') {
				/* Wildcard matches exactly one left-most label. */
				const char *dot = host;
				u32 first = 0;

				while (dot[first] && dot[first] != '.')
					first++;
				if (dot[first] == '.' && first > 0 &&
				    (u32)(hlen - first) == nlen - 1 &&
				    ascii_case_eq(name + 1, host + first,
						  nlen - 1))
					return 1;
			}
		}
	}
	return 0;
}

static int digest_tbs(const struct cert_info *ci, u8 *digest, u32 *dlen)
{
	if (ci->sig_alg == 0) {
		struct iron_sha256_ctx ctx;

		iron_sha256_init(&ctx);
		iron_sha256_update(&ctx, ci->tbs, ci->tbs_len);
		iron_sha256_final(&ctx, digest);
		*dlen = 32;
		return 0;
	}
	if (ci->sig_alg == 1) {
		struct iron_sha512_ctx ctx;

		iron_sha384_init(&ctx);
		iron_sha512_update(&ctx, ci->tbs, ci->tbs_len);
		iron_sha384_final(&ctx, digest);
		*dlen = 48;
		return 0;
	}
	if (ci->sig_alg == 2) {
		struct iron_sha512_ctx ctx;

		iron_sha512_init(&ctx);
		iron_sha512_update(&ctx, ci->tbs, ci->tbs_len);
		iron_sha512_final(&ctx, digest);
		*dlen = 64;
		return 0;
	}
	return -1;
}

static int cert_signed_by(const struct cert_info *child,
			  const struct cert_info *issuer)
{
	u8 digest[64];
	u32 dlen;

	if (!issuer->rsa)
		return -1;
	if (digest_tbs(child, digest, &dlen) < 0)
		return -1;
	return iron_rsa_verify(issuer->mod, issuer->mod_len, issuer->exponent,
			       child->sig_alg, digest, dlen,
			       child->sig, child->sig_len);
}

static int cert_time_ok(const struct cert_info *ci)
{
	struct io_rtc t;
	u64 now;

	if (!ci->has_time)
		return 1;
	if (io_rtc_read(&t) < 0 || t.year < 2000)
		return 1;
	now = (u64)t.year * 10000000000ULL + (u64)t.month * 100000000ULL +
	      (u64)t.day * 1000000ULL + (u64)t.hour * 10000ULL +
	      (u64)t.min * 100ULL + t.sec;
	return now >= ci->not_before && now <= ci->not_after;
}

int tls_verify_cert_chain(const u8 *certs_blob, u32 len, const char *hostname,
			  struct tls_rsa_key *leaf_key)
{
	struct cert_info chain[MAX_CHAIN];
	int count = 0;
	const u8 *p = certs_blob, *end = certs_blob + len;

	memset(chain, 0, sizeof(chain));
	while (p < end && count < MAX_CHAIN) {
		u32 cert_len;

		if (p + 3 > end)
			return -1;
		cert_len = ((u32)p[0] << 16) | ((u32)p[1] << 8) | p[2];
		p += 3;
		if (!cert_len || p + cert_len > end)
			return -1;
		if (cert_parse(p, cert_len, &chain[count]) < 0)
			return -1;
		p += cert_len;
		count++;
	}
	if (count < 1 || p != end)
		return -1;
	if (!chain[0].rsa)
		return -1;
	if (!hostname_match(&chain[0], hostname)) {
		io_print("tls: hostname mismatch for %s\n", hostname);
		return -1;
	}
	for (int i = 0; i < count; i++) {
		if (!cert_time_ok(&chain[i])) {
			io_print("tls: certificate outside validity window\n");
			return -1;
		}
	}
	leaf_key->mod = chain[0].mod;
	leaf_key->mod_len = chain[0].mod_len;
	leaf_key->exponent = chain[0].exponent;

	int current = 0;
	for (int depth = 0; depth < MAX_CHAIN + 1; depth++) {
		const struct cert_info *cur = &chain[current];

		for (u32 r = 0; r < tls_trust_root_count; r++) {
			struct cert_info root;

			if (cert_parse(tls_trust_roots[r].der,
				       tls_trust_roots[r].len, &root) < 0)
				continue;
			if (root.subject_len == cur->issuer_len &&
			    !memcmp(root.subject, cur->issuer, cur->issuer_len) &&
			    cert_signed_by(cur, &root) == 0) {
				if (cert_time_ok(&root) != 1)
					return -1;
				return 0;
			}
		}
		int found = -1;

		for (int i = 1; i < count; i++) {
			struct cert_info *cand = &chain[i];

			if (i == current || !cand->is_ca)
				continue;
			if (cand->subject_len != cur->issuer_len ||
			    memcmp(cand->subject, cur->issuer, cur->issuer_len))
				continue;
			if (!cert_time_ok(cand) || cert_signed_by(cur, cand) < 0)
				continue;
			found = i;
			break;
		}
		if (found < 0)
			break;
		current = found;
	}
	io_print("tls: certificate chain not trusted\n");
	return -1;
}