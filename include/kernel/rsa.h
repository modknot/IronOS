/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_RSA_H
#define _IRONOS_RSA_H

#include <kernel/types.h>

/* alg: 0 = SHA-256, 1 = SHA-384, 2 = SHA-512 (PKCS#1 v1.5). */
int iron_rsa_verify(const u8 *mod, u32 mod_len, u32 exponent,
		    unsigned int alg, const u8 *digest, u32 digest_len,
		    const u8 *sig, u32 sig_len);

#endif /* _IRONOS_RSA_H */