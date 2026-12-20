/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_AES_H
#define _IRONOS_AES_H

#include <kernel/types.h>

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

#endif /* _IRONOS_AES_H */