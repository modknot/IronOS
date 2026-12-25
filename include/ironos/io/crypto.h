/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_IO_CRYPTO_H
#define _IRONOS_IO_CRYPTO_H

#ifdef __cplusplus
extern "C" {
#endif

#include <ironos/io/types.h>

#define CRC32_INITIAL 0xffffffffu

u32 crc32_update(u32 crc, const void *buf, size_t len);
u32 crc32_finish(u32 crc);
u32 crc32_buf(const void *buf, u32 len);

struct iron_sha256_ctx {
	u32 state[8];
	u64 bit_count;
	u8 block[64];
	u32 block_used;
};

void iron_sha256_init(struct iron_sha256_ctx *ctx);
void iron_sha256_update(struct iron_sha256_ctx *ctx, const void *data,
			size_t length);
void iron_sha256_final(struct iron_sha256_ctx *ctx, u8 digest[32]);

#define IRON_SHA512_BLOCK_SIZE 128
#define IRON_SHA512_DIGEST_SIZE 64

struct iron_sha512_ctx {
	u64 state[8];
	u64 length;
	u8 block[IRON_SHA512_BLOCK_SIZE];
	u32 used;
};

void iron_sha512_init(struct iron_sha512_ctx *ctx);
void iron_sha512_update(struct iron_sha512_ctx *ctx, const void *data,
			size_t length);
void iron_sha512_final(struct iron_sha512_ctx *ctx,
		       u8 digest[IRON_SHA512_DIGEST_SIZE]);

void iron_sha384_init(struct iron_sha512_ctx *ctx);
void iron_sha384_final(struct iron_sha512_ctx *ctx, u8 digest[48]);

struct iron_aes128 {
	u32 round_key[44];
};

void iron_aes128_setkey(struct iron_aes128 *ctx, const u8 key[16]);
void iron_aes128_encrypt(const struct iron_aes128 *ctx, const u8 in[16],
			 u8 out[16]);

int iron_gcm_encrypt(const u8 key[16], const u8 iv[12],
		     const u8 *aad, u32 aad_len,
		     const u8 *in, u32 len, u8 *out, u8 tag[16]);
int iron_gcm_decrypt(const u8 key[16], const u8 iv[12],
		     const u8 *aad, u32 aad_len,
		     const u8 *in, u32 len, u8 *out,
		     const u8 tag[16]);

#define ED25519_PUBLIC_KEY_SIZE 32
#define ED25519_SIGNATURE_SIZE 64

int iron_ed25519_verify(const u8 public_key[ED25519_PUBLIC_KEY_SIZE],
			const u8 signature[ED25519_SIGNATURE_SIZE],
			const void *message, size_t message_length);

int iron_x25519_scalarmult(u8 out[32], const u8 scalar[32],
			   const u8 point[32]);
void iron_x25519_base(u8 out[32], const u8 scalar[32]);

/* alg: 0 = SHA-256, 1 = SHA-384, 2 = SHA-512 (PKCS#1 v1.5). */
int iron_rsa_verify(const u8 *mod, u32 mod_len, u32 exponent,
		    unsigned int alg, const u8 *digest, u32 digest_len,
		    const u8 *sig, u32 sig_len);

struct tls_rsa_key {
	const u8 *mod;
	u32 mod_len;
	u32 exponent;
};

struct tls_root_cert {
	const u8 *der;
	u32 len;
};

extern const struct tls_root_cert tls_trust_roots[];
extern const u32 tls_trust_root_count;

int tls_verify_cert_chain(const u8 *certs, u32 len, const char *hostname,
			  struct tls_rsa_key *leaf_key);

int tls_connect(const char *hostname, u32 ip, u16 port, u32 timeout_ms);
int tls_write(const void *data, u32 len);
int tls_read(void *buf, u32 max, u32 timeout_ms);
void tls_close(void);

#ifdef __cplusplus
}
#endif

#endif /* _IRONOS_IO_CRYPTO_H */
