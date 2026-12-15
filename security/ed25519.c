/* SPDX-License-Identifier: GPL-2.0 */
#include <kernel/ed25519.h>

#define FE_LIMBS 16
#define FE_MASK 0xffffU

typedef u32 fe[FE_LIMBS];

struct ge_point {
	fe x;
	fe y;
	fe z;
	fe t;
};

static const u32 ed25519_d[FE_LIMBS] = {
	0x78a3, 0x1359, 0x4dca, 0x75eb, 0xd8ab, 0x4141, 0x0a4d, 0x0070,
	0xe898, 0x7779, 0x4079, 0x8cc7, 0xfe73, 0x2b6f, 0x6cee, 0x5203,
};

static const u32 ed25519_p[FE_LIMBS] = {
	0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff,
	0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0x7fed,
};

static const u8 ed25519_l[32] = {
	0xed, 0xd3, 0xf5, 0x5c, 0x1a, 0x63, 0x12, 0x58,
	0xd6, 0x9c, 0xf7, 0xa2, 0xde, 0xf9, 0xde, 0x14,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x10,
};

static const u8 ed25519_basepoint[32] = {
	0x58, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66,
	0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66,
	0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66,
	0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66,
};

struct sha512_ctx {
	u64 state[8];
	u64 length;
	u8 block[128];
	u32 used;
};

static u64 load_be64(const u8 *p)
{
	u64 value = 0;
	u32 i;

	for (i = 0; i < 8; i++)
		value = (value << 8) | p[i];
	return value;
}

static void store_be64(u8 *p, u64 value)
{
	u32 i;

	for (i = 0; i < 8; i++)
		p[7 - i] = (u8)value, value >>= 8;
}

static u64 rotate_right(u64 value, u32 count)
{
	return (value >> count) | (value << (64 - count));
}

static void sha512_init(struct sha512_ctx *ctx)
{
	static const u64 initial[8] = {
		0x6a09e667f3bcc908ULL, 0xbb67ae8584caa73bULL,
		0x3c6ef372fe94f82bULL, 0xa54ff53a5f1d36f1ULL,
		0x510e527fade682d1ULL, 0x9b05688c2b3e6c1fULL,
		0x1f83d9abfb41bd6bULL, 0x5be0cd19137e2179ULL,
	};
	u32 i;

	for (i = 0; i < 8; i++)
		ctx->state[i] = initial[i];
	ctx->length = 0;
	ctx->used = 0;
}

static void sha512_transform(struct sha512_ctx *ctx, const u8 block[128])
{
	static const u64 k[80] = {
		0x428a2f98d728ae22ULL, 0x7137449123ef65cdULL,
		0xb5c0fbcfec4d3b2fULL, 0xe9b5dba5df9e44fULL,
		0x3956c25bf348b538ULL, 0x59f111f1b605d019ULL,
		0x923f82a4af194f9bULL, 0xab1c5ed5da6d8118ULL,
		0xd807aa98a3030242ULL, 0x12835b0145706fbeULL,
		0x243185be4ee4b28cULL, 0x550c7dc3d5ffb4e2ULL,
		0x72be5d74f27b896fULL, 0x80deb1fe3b1696b1ULL,
		0x9bdc06a725c71235ULL, 0xc19bf174cf692694ULL,
		0xe49b69c19ef14ad2ULL, 0xefbe4786384f25e3ULL,
		0x0fc19dc68b8cd5b5ULL, 0x240ca1cc77ac9c65ULL,
		0x2de92c6f592b0275ULL, 0x4a7484aa6ea6e483ULL,
		0x5cb0a9dcbd41fbd4ULL, 0x76f988da831153b5ULL,
		0x983e5152ee66dfabULL, 0xa831c66d2db43210ULL,
		0xb00327c898fb213fULL, 0xbf597fc7beef0ee4ULL,
		0xc6e00bf33da88fc2ULL, 0xd5a79147930aa725ULL,
		0x06ca6351e003826fULL, 0x142929670a0e6e70ULL,
		0x27b70a8546d22ffcULL, 0x2e1b21385c26c926ULL,
		0x4d2c6dfc5ac42aedULL, 0x53380d13a5794aaULL,
		0x650a73548baf63deULL, 0x766a0abb3c77b2a8ULL,
		0x81c2c92e47edaee6ULL, 0x92722c851482353bULL,
		0xa2bfe8a14cf10364ULL, 0xa81a664bbc423001ULL,
		0xc24b8b70d0f89791ULL, 0xc76c51a30654be30ULL,
		0xd192e819d6ef5218ULL, 0xd69906245565a910ULL,
		0xf40e35855771202aULL, 0x106aa07032bbd1b8ULL,
		0x19a4c116b8d2d0c8ULL, 0x1e376c085141ab53ULL,
		0x2748774cdf8eeb99ULL, 0x34b0bcb5e19b48a8ULL,
		0x391c0cb3c5c95a63ULL, 0x4ed8aa4ae3418acbULL,
		0x5b9cca4f7763e373ULL, 0x682e6ff3d6b2b8a3ULL,
		0x748f82ee5defb2fcULL, 0x78a5636f43172f60ULL,
		0x84c87814a1f0ab72ULL, 0x8cc702081a6439ecULL,
		0x90befffa23631e28ULL, 0xa4506cebde82bde9ULL,
		0xbef9a3f7b2c67915ULL, 0xc67178f2e372532bULL,
		0xca273eceea26619cULL, 0xd186b8c721c0c207ULL,
		0xeada7dd6cde0eb1eULL, 0xf57d4f7fee6ed178ULL,
		0x06f067aa72176fbaULL, 0x0a637dc5a2c898a6ULL,
		0x113f9804bef90daeULL, 0x1b710b35131c471bULL,
		0x28db77f523047d84ULL, 0x32caab7b40c72493ULL,
		0x3c9ebe0a15c9bebcULL, 0x431d67c49c100d4cULL,
		0x4cc5d4becb3e42b6ULL, 0x597f299cfc657e2aULL,
		0x5fcb6fab3ad6faecULL, 0x6c44198c4a475817ULL,
	};
	u64 w[80];
	u64 a, b, c, d, e, f, g, h;
	u32 i;

	for (i = 0; i < 16; i++)
		w[i] = load_be64(block + i * 8);
	for (; i < 80; i++) {
		u64 s0 = rotate_right(w[i - 15], 1) ^
			 rotate_right(w[i - 15], 8) ^ (w[i - 15] >> 7);
		u64 s1 = rotate_right(w[i - 2], 19) ^
			 rotate_right(w[i - 2], 61) ^ (w[i - 2] >> 6);

		w[i] = w[i - 16] + s0 + w[i - 7] + s1;
	}

	a = ctx->state[0];
	b = ctx->state[1];
	c = ctx->state[2];
	d = ctx->state[3];
	e = ctx->state[4];
	f = ctx->state[5];
	g = ctx->state[6];
	h = ctx->state[7];
	for (i = 0; i < 80; i++) {
		u64 s1 = rotate_right(e, 14) ^ rotate_right(e, 18) ^
			 rotate_right(e, 41);
		u64 choice = (e & f) ^ (~e & g);
		u64 t1 = h + s1 + choice + k[i] + w[i];
		u64 s0 = rotate_right(a, 28) ^ rotate_right(a, 34) ^
			 rotate_right(a, 39);
		u64 majority = (a & b) ^ (a & c) ^ (b & c);
		u64 t2 = s0 + majority;

		h = g;
		g = f;
		f = e;
		e = d + t1;
		d = c;
		c = b;
		b = a;
		a = t1 + t2;
	}
	ctx->state[0] += a;
	ctx->state[1] += b;
	ctx->state[2] += c;
	ctx->state[3] += d;
	ctx->state[4] += e;
	ctx->state[5] += f;
	ctx->state[6] += g;
	ctx->state[7] += h;
}

static void sha512_update(struct sha512_ctx *ctx, const void *data,
			  size_t length)
{
	const u8 *bytes = data;

	while (length) {
		u32 chunk = (u32)(sizeof(ctx->block) - ctx->used);

		if (chunk > length)
			chunk = (u32)length;
		for (u32 i = 0; i < chunk; i++)
			ctx->block[ctx->used + i] = bytes[i];
		ctx->used += chunk;
		ctx->length += (u64)chunk * 8;
		bytes += chunk;
		length -= chunk;
		if (ctx->used == sizeof(ctx->block)) {
			sha512_transform(ctx, ctx->block);
			ctx->used = 0;
		}
	}
}

static void sha512_final(struct sha512_ctx *ctx, u8 digest[64])
{
	u64 bits = ctx->length;
	u32 i;

	ctx->block[ctx->used++] = 0x80;
	if (ctx->used > 112) {
		for (i = ctx->used; i < sizeof(ctx->block); i++)
			ctx->block[i] = 0;
		sha512_transform(ctx, ctx->block);
		ctx->used = 0;
	}
	for (i = ctx->used; i < 112; i++)
		ctx->block[i] = 0;
	for (i = 0; i < 8; i++)
		ctx->block[127 - i] = (u8)(bits >> (i * 8));
	sha512_transform(ctx, ctx->block);
	for (i = 0; i < 8; i++)
		store_be64(digest + i * 8, ctx->state[i]);
}

static void fe_zero(fe out)
{
	u32 i;

	for (i = 0; i < FE_LIMBS; i++)
		out[i] = 0;
}

static void fe_one(fe out)
{
	u32 i;

	fe_zero(out);
	out[0] = 1;
	for (i = 0; i < FE_LIMBS; i++)
		;
}

static void fe_copy(fe out, const fe in)
{
	u32 i;

	for (i = 0; i < FE_LIMBS; i++)
		out[i] = in[i];
}

static void fe_normalize_u32(fe out, const u32 in[FE_LIMBS])
{
	u64 carry = 0;
	u64 value;
	u32 i;
	u32 pass;
	u32 candidate[FE_LIMBS];
	u32 borrow;

	for (i = 0; i < FE_LIMBS; i++) {
		value = (u64)in[i] + carry;
		out[i] = (u32)value & FE_MASK;
		carry = value >> 16;
	}
	value = (u64)out[0] + 38 * carry;
	out[0] = (u32)value & FE_MASK;
	carry = value >> 16;
	for (i = 1; i < FE_LIMBS; i++) {
		value = (u64)out[i] + carry;
		out[i] = (u32)value & FE_MASK;
		carry = value >> 16;
	}
	for (pass = 0; pass < 3; pass++) {
		borrow = 0;
		for (i = 0; i < FE_LIMBS; i++) {
			s32 difference =
				(s32)out[i] - (s32)ed25519_p[i] -
				(s32)borrow;

			if (difference < 0) {
				difference += 65536;
				borrow = 1;
			} else {
				borrow = 0;
			}
			candidate[i] = (u32)difference;
		}
		if (borrow)
			break;
		for (i = 0; i < FE_LIMBS; i++)
			out[i] = candidate[i];
	}
	value = (u64)out[0] + 38 * carry;
	out[0] = (u32)value & FE_MASK;
	carry = value >> 16;
	for (i = 1; i < FE_LIMBS; i++) {
		value = (u64)out[i] + carry;
		out[i] = (u32)value & FE_MASK;
		carry = value >> 16;
	}
}

static void fe_add(fe out, const fe a, const fe b)
{
	u32 t[FE_LIMBS];
	u32 i;

	for (i = 0; i < FE_LIMBS; i++)
		t[i] = a[i] + b[i];
	fe_normalize_u32(out, t);
}

static void fe_sub(fe out, const fe a, const fe b)
{
	u32 t[FE_LIMBS];
	u32 i;

	for (i = 0; i < FE_LIMBS; i++)
		t[i] = a[i] + 2 * ed25519_p[i] - b[i];
	fe_normalize_u32(out, t);
}

static void fe_neg(fe out, const fe a)
{
	fe zero;

	fe_zero(zero);
	fe_sub(out, zero, a);
}

static void fe_mul(fe out, const fe a, const fe b)
{
	u64 product[32] = {0};
	u64 carry;
	u64 value;
	u32 normalized[FE_LIMBS];
	u32 i, j;

	for (i = 0; i < FE_LIMBS; i++)
		for (j = 0; j < FE_LIMBS; j++)
			product[i + j] += (u64)a[i] * b[j];
	for (i = FE_LIMBS; i < 2 * FE_LIMBS; i++)
		product[i - FE_LIMBS] += 38 * product[i];

	carry = 0;
	for (i = 0; i < FE_LIMBS; i++) {
		value = product[i] + carry;
		normalized[i] = (u32)value & FE_MASK;
		carry = value >> 16;
	}
	normalized[0] += (u32)(38 * carry);
	fe_normalize_u32(out, normalized);
}

static void fe_square(fe out, const fe a)
{
	fe_mul(out, a, a);
}

static void fe_pow(fe out, const fe a, const u64 exponent[4])
{
	fe result;
	fe square;
	u32 bit;

	fe_one(result);
	fe_copy(square, a);
	for (bit = 255; bit < 256; bit--) {
		fe_square(result, result);
		if ((exponent[bit / 64] >> (bit % 64)) & 1) {
			fe_mul(result, result, square);
		}
		if (!bit)
			break;
	}
	fe_copy(out, result);
}

static void fe_invert(fe out, const fe a)
{
	static const u64 exponent[4] = {
		0xffffffffffffffebULL, 0xffffffffffffffffULL,
		0xffffffffffffffffULL, 0x7fffffffffffffffULL,
	};

	fe_pow(out, a, exponent);
}

static void fe_sqrt(fe out, const fe a)
{
	static const u64 exponent[4] = {
		0xfffffffffffffffeULL, 0xffffffffffffffffULL,
		0xffffffffffffffffULL, 0x0ffffffffffffffeULL,
	};

	fe_pow(out, a, exponent);
}

static int fe_frombytes(fe out, const u8 bytes[32])
{
	u32 i;
	u32 value;
	u32 borrow = 0;

	for (i = 0; i < FE_LIMBS; i++) {
		value = bytes[i * 2] | ((u32)bytes[i * 2 + 1] << 8);
		out[i] = value;
	}
	for (i = 0; i < FE_LIMBS; i++) {
		s32 difference = (s32)out[i] - (s32)ed25519_p[i] - (s32)borrow;

		if (difference < 0) {
			borrow = 1;
		} else {
			borrow = 0;
		}
	}
	return !borrow;
}

static void fe_tobytes(u8 bytes[32], const fe a)
{
	u32 normalized[FE_LIMBS];
	u32 i;

	fe_normalize_u32(normalized, a);
	for (i = 0; i < FE_LIMBS; i++) {
		bytes[i * 2] = (u8)normalized[i];
		bytes[i * 2 + 1] = (u8)(normalized[i] >> 8);
	}
}

static int fe_equal(const fe a, const fe b)
{
	u8 bytes_a[32];
	u8 bytes_b[32];
	u32 difference = 0;
	u32 i;

	fe_tobytes(bytes_a, a);
	fe_tobytes(bytes_b, b);
	for (i = 0; i < 32; i++)
		difference |= bytes_a[i] ^ bytes_b[i];
	return difference == 0;
}

static int fe_is_negative(const fe a)
{
	u8 bytes[32];

	fe_tobytes(bytes, a);
	return bytes[0] & 1;
}

static void ge_identity(struct ge_point *point)
{
	fe_zero(point->x);
	fe_one(point->y);
	fe_one(point->z);
	fe_zero(point->t);
}

static void ge_add(struct ge_point *out, const struct ge_point *a,
		   const struct ge_point *b)
{
	fe a_sum, a_diff, b_sum, b_diff;
	fe c, d, e, f, g, h;
	fe t0, t1;

	fe_add(a_sum, a->y, a->x);
	fe_sub(a_diff, a->y, a->x);
	fe_add(b_sum, b->y, b->x);
	fe_sub(b_diff, b->y, b->x);
	fe_mul(t0, a_diff, b_diff);
	fe_mul(t1, a_sum, b_sum);
	fe_sub(e, t1, t0);
	fe_add(h, t1, t0);

	fe_mul(t0, a->t, b->t);
	fe_mul(t1, t0, ed25519_d);
	fe_add(c, t1, t1);
	fe_mul(t0, a->z, b->z);
	fe_add(d, t0, t0);
	fe_sub(f, d, c);
	fe_add(g, d, c);
	fe_mul(out->x, e, f);
	fe_mul(out->y, g, h);
	fe_mul(out->t, e, h);
	fe_mul(out->z, f, g);
}

static void ge_double(struct ge_point *out, const struct ge_point *point)
{
	ge_add(out, point, point);
}

static int ge_frombytes(struct ge_point *point, const u8 bytes[32])
{
	u8 encoded_y[32];
	fe y, y2, u, v, x, x2, inverse, t0, one;
	u32 i;
	u8 sign;

	for (i = 0; i < 32; i++)
		encoded_y[i] = bytes[i];
	sign = encoded_y[31] >> 7;
	encoded_y[31] &= 0x7f;
	if (!fe_frombytes(y, encoded_y))
		return 0;

	fe_square(y2, y);
	fe_one(t0);
	fe_sub(u, y2, t0);
	fe_mul(t0, y2, ed25519_d);
	fe_one(one);
	fe_add(v, t0, one);
	fe_invert(inverse, v);
	fe_mul(x2, u, inverse);
	fe_sqrt(x, x2);
	fe_square(t0, x);
	if (!fe_equal(t0, x2))
		return 0;
	if (fe_is_negative(x) != sign)
		fe_neg(x, x);
	fe_copy(point->x, x);
	fe_copy(point->y, y);
	fe_one(point->z);
	fe_mul(point->t, x, y);
	return 1;
}

static int ge_equal(const struct ge_point *a, const struct ge_point *b)
{
	fe left_x, left_y, right_x, right_y;

	fe_mul(left_x, a->x, b->z);
	fe_mul(right_x, b->x, a->z);
	fe_mul(left_y, a->y, b->z);
	fe_mul(right_y, b->y, a->z);
	return fe_equal(left_x, right_x) && fe_equal(left_y, right_y);
}

static void ge_copy(struct ge_point *out, const struct ge_point *in);

static void ge_scalar_multiply(struct ge_point *out,
			       const struct ge_point *point,
			       const u8 scalar[32])
{
	struct ge_point result;
	struct ge_point doubled;
	u32 bit;

	ge_identity(&result);
	for (bit = 255; bit < 256; bit--) {
		ge_double(&doubled, &result);
		if ((scalar[bit / 8] >> (bit % 8)) & 1)
			ge_add(&result, &doubled, point);
		else
			ge_copy(&result, &doubled);
		if (!bit)
			break;
	}
	ge_copy(out, &result);
}

static void ge_copy(struct ge_point *out, const struct ge_point *in)
{
	fe_copy(out->x, in->x);
	fe_copy(out->y, in->y);
	fe_copy(out->z, in->z);
	fe_copy(out->t, in->t);
}

static int scalar_less_than_l(const u8 scalar[32])
{
	u32 i;
	s32 borrow = 0;

	for (i = 0; i < 32; i++) {
		s32 difference = (s32)scalar[i] - (s32)ed25519_l[i] - borrow;

		borrow = difference < 0;
	}
	return borrow;
}

static void scalar_subtract(u8 out[64], const u8 input[64], u32 shift)
{
	u32 borrow = 0;
	u32 i;

	for (i = 0; i < 64; i++) {
		u32 sub = i >= shift && i - shift < 32 ? ed25519_l[i - shift] : 0;
		s32 value = (s32)input[i] - (s32)sub - (s32)borrow;

		borrow = value < 0;
		out[i] = (u8)value;
	}
}

static void scalar_reduce(u8 out[32], const u8 digest[64])
{
	u8 remainder[64];
	u32 i;

	for (i = 0; i < 64; i++)
		remainder[i] = digest[i];
	for (i = 511; i >= 253; i--) {
		u8 shifted[64];
		u32 j;

		if (!((remainder[i / 8] >> (i % 8)) & 1))
			continue;
		for (j = 0; j < 64; j++)
			shifted[j] = remainder[j];
		scalar_subtract(shifted, remainder, i - 252);
		for (j = 0; j < 64; j++)
			remainder[j] = shifted[j];
	}
	if (!scalar_less_than_l(remainder))
		scalar_subtract(remainder, remainder, 0);
	for (i = 0; i < 32; i++)
		out[i] = remainder[i];
}

int iron_ed25519_verify(const u8 public_key[32], const u8 signature[64],
			const void *message, size_t message_length)
{
	struct sha512_ctx ctx;
	struct ge_point public_point;
	struct ge_point signature_point;
	struct ge_point basepoint;
	struct ge_point left;
	struct ge_point right;
	struct ge_point public_multiple;
	u8 digest[64];
	u8 challenge[32];
	u8 encoded_r[32];
	u8 encoded_s[32];
	u32 i;

	if (!public_key || !signature || (!message && message_length))
		return 0;
	for (i = 0; i < 32; i++)
		encoded_r[i] = signature[i];
	for (i = 0; i < 32; i++)
		encoded_s[i] = signature[32 + i];
	if (!scalar_less_than_l(encoded_s))
		return 0;
	if (!ge_frombytes(&public_point, public_key))
		return 0;
	if (!ge_frombytes(&signature_point, encoded_r))
		return 0;
	if (!ge_frombytes(&basepoint, ed25519_basepoint))
		return 0;

	sha512_init(&ctx);
	sha512_update(&ctx, encoded_r, 32);
	sha512_update(&ctx, public_key, 32);
	sha512_update(&ctx, message, message_length);
	sha512_final(&ctx, digest);
	scalar_reduce(challenge, digest);

	ge_scalar_multiply(&left, &basepoint, encoded_s);
	ge_scalar_multiply(&public_multiple, &public_point, challenge);
	ge_add(&right, &signature_point, &public_multiple);
	return ge_equal(&left, &right);
}
