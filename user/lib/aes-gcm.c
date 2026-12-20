/* SPDX-License-Identifier: GPL-2.0 */
/* AES-128 block cipher and GCM authenticated encryption (NIST SP 800-38D). */

#include <ironos/io/crypto.h>
#include <ironos/io/string.h>

static const u8 sbox[256] = {
	0x63,0x7c,0x77,0x7b,0xf2,0x6b,0x6f,0xc5,0x30,0x01,0x67,0x2b,0xfe,0xd7,0xab,0x76,
	0xca,0x82,0xc9,0x7d,0xfa,0x59,0x47,0xf0,0xad,0xd4,0xa2,0xaf,0x9c,0xa4,0x72,0xc0,
	0xb7,0xfd,0x93,0x26,0x36,0x3f,0xf7,0xcc,0x34,0xa5,0xe5,0xf1,0x71,0xd8,0x31,0x15,
	0x04,0xc7,0x23,0xc3,0x18,0x96,0x05,0x9a,0x07,0x12,0x80,0xe2,0xeb,0x27,0xb2,0x75,
	0x09,0x83,0x2c,0x1a,0x1b,0x6e,0x5a,0xa0,0x52,0x3b,0xd6,0xb3,0x29,0xe3,0x2f,0x84,
	0x53,0xd1,0x00,0xed,0x20,0xfc,0xb1,0x5b,0x6a,0xcb,0xbe,0x39,0x4a,0x4c,0x58,0xcf,
	0xd0,0xef,0xaa,0xfb,0x43,0x4d,0x33,0x85,0x45,0xf9,0x02,0x7f,0x50,0x3c,0x9f,0xa8,
	0x51,0xa3,0x40,0x8f,0x92,0x9d,0x38,0xf5,0xbc,0xb6,0xda,0x21,0x10,0xff,0xf3,0xd2,
	0xcd,0x0c,0x13,0xec,0x5f,0x97,0x44,0x17,0xc4,0xa7,0x7e,0x3d,0x64,0x5d,0x19,0x73,
	0x60,0x81,0x4f,0xdc,0x22,0x2a,0x90,0x88,0x46,0xee,0xb8,0x14,0xde,0x5e,0x0b,0xdb,
	0xe0,0x32,0x3a,0x0a,0x49,0x06,0x24,0x5c,0xc2,0xd3,0xac,0x62,0x91,0x95,0xe4,0x79,
	0xe7,0xc8,0x37,0x6d,0x8d,0xd5,0x4e,0xa9,0x6c,0x56,0xf4,0xea,0x65,0x7a,0xae,0x08,
	0xba,0x78,0x25,0x2e,0x1c,0xa6,0xb4,0xc6,0xe8,0xdd,0x74,0x1f,0x4b,0xbd,0x8b,0x8a,
	0x70,0x3e,0xb5,0x66,0x48,0x03,0xf6,0x0e,0x61,0x35,0x57,0xb9,0x86,0xc1,0x1d,0x9e,
	0xe1,0xf8,0x98,0x11,0x69,0xd9,0x8e,0x94,0x9b,0x1e,0x87,0xe9,0xce,0x55,0x28,0xdf,
	0x8c,0xa1,0x89,0x0d,0xbf,0xe6,0x42,0x68,0x41,0x99,0x2d,0x0f,0xb0,0x54,0xbb,0x16,
};

static const u8 rcon[10] = { 0x01, 0x02, 0x04, 0x08, 0x10, 0x20, 0x40, 0x80, 0x1b, 0x36 };

static u32 sub_word(u32 w)
{
	return ((u32)sbox[(w >> 24) & 0xff] << 24) |
	       ((u32)sbox[(w >> 16) & 0xff] << 16) |
	       ((u32)sbox[(w >> 8) & 0xff] << 8) |
	       (u32)sbox[w & 0xff];
}

static u32 rot_word(u32 w)
{
	return (w << 8) | (w >> 24);
}

void iron_aes128_setkey(struct iron_aes128 *ctx, const u8 key[16])
{
	u32 *rk = ctx->round_key;

	for (int i = 0; i < 4; i++)
		rk[i] = ((u32)key[i * 4] << 24) | ((u32)key[i * 4 + 1] << 16) |
			((u32)key[i * 4 + 2] << 8) | key[i * 4 + 3];
	for (int i = 4; i < 44; i++) {
		u32 t = rk[i - 1];

		if (i % 4 == 0)
			t = sub_word(rot_word(t)) ^ ((u32)rcon[i / 4 - 1] << 24);
		rk[i] = rk[i - 4] ^ t;
	}
}

static u8 xtime(u8 x)
{
	return (u8)((x << 1) ^ ((x & 0x80) ? 0x1b : 0));
}

void iron_aes128_encrypt(const struct iron_aes128 *ctx, const u8 in[16],
			 u8 out[16])
{
	u8 s[16];

	for (int i = 0; i < 16; i++)
		s[i] = in[i] ^ (u8)(ctx->round_key[i / 4] >> (24 - (i % 4) * 8));
	for (int round = 1; round <= 10; round++) {
		u8 t[16];

		for (int i = 0; i < 16; i++)
			t[i] = sbox[s[i]];
		/* ShiftRows: state index = 4*col + row. */
		for (int row = 0; row < 4; row++) {
			u8 tmp[4];

			for (int col = 0; col < 4; col++)
				tmp[col] = t[4 * col + row];
			for (int col = 0; col < 4; col++)
				s[4 * col + row] = tmp[(col + row) % 4];
		}
		if (round != 10) {
			for (int col = 0; col < 4; col++) {
				u8 a0 = s[col * 4], a1 = s[col * 4 + 1];
				u8 a2 = s[col * 4 + 2], a3 = s[col * 4 + 3];
				u8 all = a0 ^ a1 ^ a2 ^ a3;
				u8 b0 = a0 ^ all ^ xtime(a0 ^ a1);
				u8 b1 = a1 ^ all ^ xtime(a1 ^ a2);
				u8 b2 = a2 ^ all ^ xtime(a2 ^ a3);
				u8 b3 = a3 ^ all ^ xtime(a3 ^ a0);

				s[col * 4] = b0;
				s[col * 4 + 1] = b1;
				s[col * 4 + 2] = b2;
				s[col * 4 + 3] = b3;
			}
		}
		for (int i = 0; i < 16; i++)
			s[i] ^= (u8)(ctx->round_key[round * 4 + i / 4] >>
				     (24 - (i % 4) * 8));
	}
	memcpy(out, s, 16);
}

static void ghash_mul(u8 x[16], const u8 h[16])
{
	u8 z[16];
	u8 v[16];
	u8 lsb;

	memset(z, 0, 16);
	memcpy(v, h, 16);
	for (int i = 0; i < 128; i++) {
		u8 bit = (u8)((x[i >> 3] >> (7 - (i & 7))) & 1);

		for (int j = 0; j < 16; j++)
			z[j] ^= (u8)(v[j] & (u8)-(s8)bit);
		lsb = v[15] & 1;
		for (int j = 15; j > 0; j--)
			v[j] = (u8)((v[j] >> 1) | (v[j - 1] << 7));
		v[0] >>= 1;
		if (lsb)
			v[0] ^= 0xe1;
	}
	memcpy(x, z, 16);
}

static void ghash_update(u8 y[16], const u8 h[16], const u8 *data, u32 len)
{
	while (len) {
		u32 chunk = len > 16 ? 16 : len;

		for (u32 i = 0; i < chunk; i++)
			y[i] ^= data[i];
		ghash_mul(y, h);
		data += chunk;
		len -= chunk;
	}
}

static void inc32(u8 counter[16])
{
	for (int i = 15; i >= 12; i--) {
		if (++counter[i])
			break;
	}
}

static void ghash_bytes(u8 y[16], const u8 h[16], const u8 *data, u32 len)
{
	u32 full = len & ~15u;

	for (u32 off = 0; off < full; off += 16)
		ghash_update(y, h, data + off, 16);
	if (len & 15) {
		u8 block[16];

		memset(block, 0, 16);
		memcpy(block, data + full, len & 15);
		ghash_update(y, h, block, 16);
	}
}

static void gcm_crypt(const u8 key[16], const u8 iv[12], const u8 *in,
		      u8 *out, u32 len, const u8 *aad, u32 aad_len, u8 tag[16],
		      int decrypt)
{
	struct iron_aes128 aes;
	u8 h[16], j0[16], y[16], ctr[16], stream[16], lenblock[16];

	iron_aes128_setkey(&aes, key);
	memset(h, 0, 16);
	iron_aes128_encrypt(&aes, h, h);
	memcpy(j0, iv, 12);
	j0[12] = j0[13] = j0[14] = 0;
	j0[15] = 1;
	memcpy(ctr, j0, 16);
	inc32(ctr);
	memset(y, 0, 16);
	if (aad_len) {
		ghash_bytes(y, h, aad, aad_len);
	}
	/* GHASH covers ciphertext, so for decrypt hash it before in/out alias. */
	if (decrypt)
		ghash_bytes(y, h, in, len);
	for (u32 off = 0; off < len; off += 16) {
		u32 chunk = len - off > 16 ? 16 : len - off;

		iron_aes128_encrypt(&aes, ctr, stream);
		for (u32 i = 0; i < chunk; i++)
			out[off + i] = in[off + i] ^ stream[i];
		inc32(ctr);
	}
	if (!decrypt)
		ghash_bytes(y, h, out, len);
	for (int i = 0; i < 8; i++) {
		lenblock[7 - i] = (u8)(((u64)aad_len * 8) >> (i * 8));
		lenblock[15 - i] = (u8)(((u64)len * 8) >> (i * 8));
	}
	ghash_update(y, h, lenblock, 16);
	iron_aes128_encrypt(&aes, j0, stream);
	for (int i = 0; i < 16; i++)
		tag[i] = y[i] ^ stream[i];
}

int iron_gcm_encrypt(const u8 key[16], const u8 iv[12],
		     const u8 *aad, u32 aad_len,
		     const u8 *in, u32 len, u8 *out, u8 tag[16])
{
	gcm_crypt(key, iv, in, out, len, aad, aad_len, tag, 0);
	return 0;
}

int iron_gcm_decrypt(const u8 key[16], const u8 iv[12],
		     const u8 *aad, u32 aad_len,
		     const u8 *in, u32 len, u8 *out,
		     const u8 tag[16])
{
	u8 calc[16], diff = 0;

	gcm_crypt(key, iv, in, out, len, aad, aad_len, calc, 1);
	for (int i = 0; i < 16; i++)
		diff |= (u8)(calc[i] ^ tag[i]);
	return diff ? -1 : 0;
}