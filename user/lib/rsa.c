/* SPDX-License-Identifier: GPL-2.0 */
/* RSA public-key operation and PKCS#1 v1.5 signature verification. */

#include <ironos/io/crypto.h>
#include <ironos/io/string.h>

#define BN_LIMBS 128
#define BN_BITS 4096

static u32 bn_bitlen(const u32 *a, int n)
{
	int i = n - 1;

	while (i > 0 && !a[i])
		i--;
	if (!a[i])
		return 0;
	u32 top = a[i], bits = 0;

	while (top) {
		bits++;
		top >>= 1;
	}
	return (u32)i * 32 + bits;
}

static void bn_from_bytes(u32 *out, int n, const u8 *bytes, u32 len)
{
	memset(out, 0, (size_t)n * 4);
	for (u32 i = 0; i < len && i < (u32)n * 4; i++) {
		u32 b = bytes[len - 1 - i];
		out[i / 4] |= b << ((i % 4) * 8);
	}
}

static void bn_to_bytes(const u32 *a, int n, u8 *out, u32 out_len)
{
	for (u32 i = 0; i < out_len; i++) {
		u32 limb = (i / 4) < (u32)n ? a[i / 4] : 0;
		out[out_len - 1 - i] = (u8)(limb >> ((i % 4) * 8));
	}
}

static int bn_cmp(const u32 *a, const u32 *b, int n)
{
	for (int i = n - 1; i >= 0; i--) {
		if (a[i] != b[i])
			return a[i] > b[i] ? 1 : -1;
	}
	return 0;
}

static u32 bn_sub(u32 *a, const u32 *b, int n)
{
	u64 borrow = 0;

	for (int i = 0; i < n; i++) {
		u64 av = a[i], bv = (u64)b[i] + borrow;
		if (av >= bv) {
			a[i] = (u32)(av - bv);
			borrow = 0;
		} else {
			a[i] = (u32)(av + ((u64)1 << 32) - bv);
			borrow = 1;
		}
	}
	return (u32)borrow;
}

struct mont_ctx {
	const u32 *n;
	int k;
	u32 n0inv;
	u32 r2[BN_LIMBS];
	u32 one[BN_LIMBS];
};

static void mont_init(struct mont_ctx *m, const u32 *n, int k)
{
	u32 inv = 1;

	m->n = n;
	m->k = k;
	for (int i = 0; i < 5; i++)
		inv *= 2 - n[0] * inv;
	m->n0inv = (u32)(0u - inv);
	memset(m->r2, 0, sizeof(m->r2));
	m->r2[0] = 1;
	for (u32 i = 0; i < (u32)k * 64; i++) {
		u32 carry = 0;

		for (int j = 0; j < k; j++) {
			u32 next = m->r2[j] >> 31;
			m->r2[j] = (m->r2[j] << 1) | carry;
			carry = next;
		}
		if (carry || bn_cmp(m->r2, n, k) >= 0)
			bn_sub(m->r2, n, k);
	}
	memset(m->one, 0, sizeof(m->one));
	m->one[0] = 1;
}

static void mont_mul(const struct mont_ctx *m, const u32 *a, const u32 *b,
		     u32 *out)
{
	u32 t[BN_LIMBS + 2];
	int k = m->k;

	for (int i = 0; i < k + 2; i++)
		t[i] = 0;
	for (int i = 0; i < k; i++) {
		u64 carry = 0;

		for (int j = 0; j < k; j++) {
			u64 s = (u64)a[j] * b[i] + t[j] + carry;
			t[j] = (u32)s;
			carry = s >> 32;
		}
		u64 s = (u64)t[k] + carry;
		t[k] = (u32)s;
		t[k + 1] = (u32)(s >> 32);

		u32 q = t[0] * m->n0inv;
		u64 s0 = (u64)t[0] + (u64)q * m->n[0];
		carry = s0 >> 32;
		for (int j = 1; j < k; j++) {
			s = (u64)q * m->n[j] + t[j] + carry;
			t[j - 1] = (u32)s;
			carry = s >> 32;
		}
		s = (u64)t[k] + carry;
		t[k - 1] = (u32)s;
		t[k] = (u32)((s >> 32) + t[k + 1]);
		t[k + 1] = 0;
	}
	while (t[k] || bn_cmp(t, m->n, k) >= 0) {
		u32 borrow = bn_sub(t, m->n, k);

		t[k] -= borrow;
	}
	for (int i = 0; i < k; i++)
		out[i] = t[i];
}

static int rsa_modpow(u32 *out, const u32 *base_in, u32 exponent,
		      const u32 *mod, int k)
{
	struct mont_ctx m;
	static u32 base[BN_LIMBS], result[BN_LIMBS], tmp[BN_LIMBS];

	mont_init(&m, mod, k);
	mont_mul(&m, base_in, m.r2, base);
	mont_mul(&m, m.one, m.r2, result);
	for (int i = 31; i >= 0; i--) {
		mont_mul(&m, result, result, tmp);
		memcpy(result, tmp, (size_t)k * 4);
		if ((exponent >> i) & 1) {
			mont_mul(&m, result, base, tmp);
			memcpy(result, tmp, (size_t)k * 4);
		}
	}
	mont_mul(&m, result, m.one, out);
	return 0;
}

static const u8 *digest_prefix(unsigned int alg, u32 *plen)
{
	static const u8 p256[19] = {
		0x30, 0x31, 0x30, 0x0d, 0x06, 0x09, 0x60, 0x86, 0x48, 0x01,
		0x65, 0x03, 0x04, 0x02, 0x01, 0x05, 0x00, 0x04, 0x20,
	};
	static const u8 p384[19] = {
		0x30, 0x41, 0x30, 0x0d, 0x06, 0x09, 0x60, 0x86, 0x48, 0x01,
		0x65, 0x03, 0x04, 0x02, 0x02, 0x05, 0x00, 0x04, 0x30,
	};
	static const u8 p512[19] = {
		0x30, 0x51, 0x30, 0x0d, 0x06, 0x09, 0x60, 0x86, 0x48, 0x01,
		0x65, 0x03, 0x04, 0x02, 0x03, 0x05, 0x00, 0x04, 0x40,
	};

	*plen = 19;
	if (alg == 1)
		return p384;
	if (alg == 2)
		return p512;
	return p256;
}

int iron_rsa_verify(const u8 *mod, u32 mod_len, u32 exponent,
		    unsigned int alg, const u8 *digest, u32 digest_len,
		    const u8 *sig, u32 sig_len)
{
	static u32 n[BN_LIMBS], s[BN_LIMBS], r[BN_LIMBS];
	static u8 em[512];
	int k;
	u32 bits;

	if (!mod_len || mod_len > 512 || !sig || !sig_len ||
	    sig_len > mod_len || !digest || !exponent)
		return -1;
	bits = 0;
	for (u32 i = 0; i < mod_len; i++) {
		if (mod[i]) {
			bits = (mod_len - i - 1) * 8;
			u8 top = mod[i];
			while (top) {
				bits++;
				top >>= 1;
			}
			break;
		}
	}
	if (!bits || bits > BN_BITS)
		return -1;
	k = (int)(bits + 31) / 32;
	bn_from_bytes(n, k, mod, mod_len);
	if (!(n[0] & 1))
		return -1;
	bn_from_bytes(s, k, sig, sig_len);
	if (bn_cmp(s, n, k) >= 0)
		return -1;
	rsa_modpow(r, s, exponent, n, k);
	bn_to_bytes(r, k, em, mod_len);
	{
		u32 plen;
		const u8 *prefix = digest_prefix(alg, &plen);
		u32 need = plen + digest_len;
		u32 sep;

		if (mod_len < need + 11)
			return -1;
		if (em[0] != 0 || em[1] != 1)
			return -1;
		sep = 2;
		while (sep < mod_len && em[sep] == 0xff)
			sep++;
		if (sep < 10 || sep >= mod_len || em[sep] != 0)
			return -1;
		if (mod_len - sep - 1 != need)
			return -1;
		if (memcmp(em + sep + 1, prefix, plen) != 0)
			return -1;
		if (memcmp(em + sep + 1 + plen, digest, digest_len) != 0)
			return -1;
	}
	return 0;
}