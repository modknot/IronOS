/* SPDX-License-Identifier: GPL-2.0 */
#include <ironos/io/crypto.h>
#include <ironos/io/string.h>
#include <ironos/io/types.h>

static const u32 sha256_k[64] = {
	0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5,
	0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
	0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3,
	0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
	0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc,
	0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
	0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7,
	0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
	0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13,
	0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
	0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3,
	0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
	0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5,
	0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
	0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208,
	0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2,
};
static u32 rotate_right(u32 value, u32 count)
{
	return (value >> count) | (value << (32 - count));
}

static u32 load_be32(const u8 *p)
{
	return ((u32)p[0] << 24) | ((u32)p[1] << 16) |
	       ((u32)p[2] << 8) | p[3];
}

static void store_be32(u8 *p, u32 value)
{
	p[0] = (u8)(value >> 24);
	p[1] = (u8)(value >> 16);
	p[2] = (u8)(value >> 8);
	p[3] = (u8)value;
}

static void sha256_transform(struct iron_sha256_ctx *ctx, const u8 *block)
{
	u32 w[64];
	u32 a, b, c, d, e, f, g, h;
	u32 i;

	for (i = 0; i < 16; i++)
		w[i] = load_be32(block + i * 4);
	for (; i < 64; i++) {
		u32 s0 = rotate_right(w[i - 15], 7) ^
			 rotate_right(w[i - 15], 18) ^ (w[i - 15] >> 3);
		u32 s1 = rotate_right(w[i - 2], 17) ^
			 rotate_right(w[i - 2], 19) ^ (w[i - 2] >> 10);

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
	for (i = 0; i < 64; i++) {
		u32 s1 = rotate_right(e, 6) ^ rotate_right(e, 11) ^
			 rotate_right(e, 25);
		u32 choice = (e & f) ^ (~e & g);
		u32 t1 = h + s1 + choice + sha256_k[i] + w[i];
		u32 s0 = rotate_right(a, 2) ^ rotate_right(a, 13) ^
			 rotate_right(a, 22);
		u32 majority = (a & b) ^ (a & c) ^ (b & c);
		u32 t2 = s0 + majority;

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

void iron_sha256_init(struct iron_sha256_ctx *ctx)
{
	static const u32 initial[8] = {
		0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
		0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19,
	};

	memcpy(ctx->state, initial, sizeof(initial));
	ctx->bit_count = 0;
	ctx->block_used = 0;
}

void iron_sha256_update(struct iron_sha256_ctx *ctx, const void *input,
			size_t length)
{
	const u8 *bytes = input;

	while (length) {
		u32 chunk = (u32)(sizeof(ctx->block) - ctx->block_used);

		if (chunk > length)
			chunk = (u32)length;
		memcpy(ctx->block + ctx->block_used, bytes, chunk);
		ctx->block_used += chunk;
		ctx->bit_count += (u64)chunk * 8;
		bytes += chunk;
		length -= chunk;
		if (ctx->block_used == sizeof(ctx->block)) {
			sha256_transform(ctx, ctx->block);
			ctx->block_used = 0;
		}
	}
}

void iron_sha256_final(struct iron_sha256_ctx *ctx, u8 digest[32])
{
	u64 bits = ctx->bit_count;
	u32 i;

	ctx->block[ctx->block_used++] = 0x80;
	if (ctx->block_used > 56) {
		memset(ctx->block + ctx->block_used, 0,
		       sizeof(ctx->block) - ctx->block_used);
		sha256_transform(ctx, ctx->block);
		ctx->block_used = 0;
	}
	memset(ctx->block + ctx->block_used, 0, 56 - ctx->block_used);
	for (i = 0; i < 8; i++)
		ctx->block[63 - i] = (u8)(bits >> (i * 8));
	sha256_transform(ctx, ctx->block);
	for (i = 0; i < 8; i++)
		store_be32(digest + i * 4, ctx->state[i]);
	memset(ctx, 0, sizeof(*ctx));
}
