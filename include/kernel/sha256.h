/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_SHA256_H
#define _IRONOS_SHA256_H

#include <kernel/types.h>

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

#endif /* _IRONOS_SHA256_H */
