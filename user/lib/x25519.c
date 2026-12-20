/* SPDX-License-Identifier: GPL-2.0 */
/* Curve25519 scalar multiplication (X25519, RFC 7748). */

#include <ironos/io/crypto.h>
#include <ironos/io/string.h>

typedef s64 gf[16];

static void car25519(gf o)
{
	for (int i = 0; i < 16; i++) {
		o[i] += (1LL << 16);
		s64 c = o[i] >> 16;
		o[(i + 1) * (i < 15)] += c - 1 + 37 * (c - 1) * (i == 15);
		o[i] -= c << 16;
	}
}

static void sel25519(gf p, gf q, int b)
{
	s64 c = ~(s64)(b - 1);

	for (int i = 0; i < 16; i++) {
		s64 t = c & (p[i] ^ q[i]);
		p[i] ^= t;
		q[i] ^= t;
	}
}

static void pack25519(u8 out[32], const gf n)
{
	gf m, t;

	for (int i = 0; i < 16; i++)
		t[i] = n[i];
	car25519(t);
	car25519(t);
	car25519(t);
	for (int j = 0; j < 2; j++) {
		m[0] = t[0] - 0xffed;
		for (int i = 1; i < 15; i++) {
			m[i] = t[i] - 0xffff - ((m[i - 1] >> 16) & 1);
			m[i - 1] &= 0xffff;
		}
		m[15] = t[15] - 0x7fff - ((m[14] >> 16) & 1);
		s64 b = (m[15] >> 16) & 1;
		m[14] &= 0xffff;
		sel25519(t, m, 1 - (int)b);
	}
	for (int i = 0; i < 16; i++) {
		out[2 * i] = (u8)(t[i] & 0xff);
		out[2 * i + 1] = (u8)(t[i] >> 8);
	}
}

static void unpack25519(gf o, const u8 in[32])
{
	for (int i = 0; i < 16; i++)
		o[i] = in[2 * i] + ((s64)in[2 * i + 1] << 8);
	o[15] &= 0x7fff;
}

static void add_gf(gf o, const gf a, const gf b)
{
	for (int i = 0; i < 16; i++)
		o[i] = a[i] + b[i];
}

static void sub_gf(gf o, const gf a, const gf b)
{
	for (int i = 0; i < 16; i++)
		o[i] = a[i] - b[i];
}

static void mul_gf(gf o, const gf a, const gf b)
{
	s64 t[31];

	for (int i = 0; i < 31; i++)
		t[i] = 0;
	for (int i = 0; i < 16; i++)
		for (int j = 0; j < 16; j++)
			t[i + j] += a[i] * b[j];
	for (int i = 0; i < 15; i++)
		t[i] += 38 * t[i + 16];
	for (int i = 0; i < 16; i++)
		o[i] = t[i];
	car25519(o);
	car25519(o);
}

static void sq_gf(gf o, const gf a)
{
	mul_gf(o, a, a);
}

static void inv25519(gf o, const gf i)
{
	gf c;

	for (int a = 0; a < 16; a++)
		c[a] = i[a];
	for (int a = 253; a >= 0; a--) {
		sq_gf(c, c);
		if (a != 2 && a != 4)
			mul_gf(c, c, i);
	}
	for (int a = 0; a < 16; a++)
		o[a] = c[a];
}

int iron_x25519_scalarmult(u8 out[32], const u8 scalar[32],
			   const u8 point[32])
{
	static const gf _121665 = { 0xdb41, 1 };
	u8 z[32];
	gf x, a, b, c, d, e, f;

	for (int i = 0; i < 32; i++)
		z[i] = scalar[i];
	z[0] &= 248;
	z[31] &= 127;
	z[31] |= 64;
	unpack25519(x, point);
	for (int i = 0; i < 16; i++) {
		a[i] = 0;
		b[i] = x[i];
		c[i] = 0;
		d[i] = 0;
	}
	a[0] = 1;
	d[0] = 1;
	for (int i = 254; i >= 0; i--) {
		int r = (z[i >> 3] >> (i & 7)) & 1;

		sel25519(a, b, r);
		sel25519(c, d, r);
		add_gf(e, a, c);
		sub_gf(a, a, c);
		add_gf(c, b, d);
		sub_gf(b, b, d);
		sq_gf(d, e);
		sq_gf(f, a);
		mul_gf(a, c, a);
		mul_gf(c, b, e);
		add_gf(e, a, c);
		sub_gf(a, a, c);
		sq_gf(b, a);
		sub_gf(c, d, f);
		mul_gf(a, c, _121665);
		add_gf(a, a, d);
		mul_gf(c, c, a);
		mul_gf(a, d, f);
		mul_gf(d, b, x);
		sq_gf(b, e);
		sel25519(a, b, r);
		sel25519(c, d, r);
	}
	inv25519(c, c);
	mul_gf(a, a, c);
	pack25519(out, a);
	return 0;
}

void iron_x25519_base(u8 out[32], const u8 scalar[32])
{
	u8 base[32];

	memset(base, 0, 32);
	base[0] = 9;
	iron_x25519_scalarmult(out, scalar, base);
}