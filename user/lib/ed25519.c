/* SPDX-License-Identifier: GPL-2.0 */
#include <ironos/io/crypto.h>
#include <ironos/io/crypto.h>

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
	0xffed, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff,
	0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0x7fff,
};

static const u32 ed25519_sqrt_m1[FE_LIMBS] = {
	0xa0b0, 0x4a0e, 0x1b27, 0xc4ee, 0xe478, 0xad2f, 0x1806, 0x2f43,
	0xd7a7, 0x3dfb, 0x0099, 0x2b4d, 0xdf0b, 0x4fc1, 0x2480, 0x2b83,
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


static void fe_zero(fe out)
{
	u32 i;

	for (i = 0; i < FE_LIMBS; i++)
		out[i] = 0;
}

static void fe_one(fe out)
{
	fe_zero(out);
	out[0] = 1;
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
	while (carry) {
		value = (u64)out[0] + 38 * carry;
		out[0] = (u32)value & FE_MASK;
		carry = value >> 16;
		for (i = 1; i < FE_LIMBS && carry; i++) {
			value = (u64)out[i] + carry;
			out[i] = (u32)value & FE_MASK;
			carry = value >> 16;
		}
	}
	for (pass = 0; pass < 2; pass++) {
		borrow = 0;
		for (i = 0; i < FE_LIMBS; i++) {
			s32 difference = (s32)out[i] - (s32)ed25519_p[i] -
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

static int fe_equal(const fe a, const fe b);

static void fe_sqrt(fe out, const fe a)
{
	static const u64 exponent[4] = {
		0xfffffffffffffffeULL, 0xffffffffffffffffULL,
		0xffffffffffffffffULL, 0x0fffffffffffffffULL,
	};
	fe candidate;
	fe square;

	fe_pow(candidate, a, exponent);
	fe_square(square, candidate);
	if (!fe_equal(square, a))
		fe_mul(candidate, candidate, ed25519_sqrt_m1);
	fe_copy(out, candidate);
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
	return borrow;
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

static int scalar_at_least_l(const u8 value[33])
{
	u32 i;

	if (value[32])
		return 1;
	for (i = 32; i-- > 0;) {
		if (value[i] != ed25519_l[i])
			return value[i] > ed25519_l[i];
	}
	return 0;
}

static void scalar_subtract_l(u8 value[33])
{
	u32 borrow = 0;
	u32 i;

	for (i = 0; i < 32; i++) {
		s32 difference =
			(s32)value[i] - (s32)ed25519_l[i] - (s32)borrow;

		borrow = difference < 0;
		value[i] = (u8)difference;
	}
	value[32] = (u8)(value[32] - borrow);
}

static void scalar_reduce(u8 out[32], const u8 digest[64])
{
	u8 remainder[33] = { 0 };
	u32 bit;
	u32 i;

	for (bit = 512; bit-- > 0;) {
		u32 carry = (digest[bit / 8] >> (bit % 8)) & 1;

		for (i = 0; i < sizeof(remainder); i++) {
			u32 next = remainder[i] >> 7;

			remainder[i] = (u8)((remainder[i] << 1) | carry);
			carry = next;
		}
		if (scalar_at_least_l(remainder))
			scalar_subtract_l(remainder);
	}
	for (i = 0; i < 32; i++)
		out[i] = remainder[i];
}

int iron_ed25519_verify(const u8 public_key[32], const u8 signature[64],
			const void *message, size_t message_length)
{
	struct iron_sha512_ctx ctx;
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

	iron_sha512_init(&ctx);
	iron_sha512_update(&ctx, encoded_r, 32);
	iron_sha512_update(&ctx, public_key, 32);
	iron_sha512_update(&ctx, message, message_length);
	iron_sha512_final(&ctx, digest);
	scalar_reduce(challenge, digest);

	ge_scalar_multiply(&left, &basepoint, encoded_s);
	ge_scalar_multiply(&public_multiple, &public_point, challenge);
	ge_add(&right, &signature_point, &public_multiple);
	return ge_equal(&left, &right);
}