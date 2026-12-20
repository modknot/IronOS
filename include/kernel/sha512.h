/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_SHA512_H
#define _IRONOS_SHA512_H

#include <kernel/types.h>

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

#endif /* _IRONOS_SHA512_H */