/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_ED25519_H
#define _IRONOS_ED25519_H

#include <kernel/types.h>

#define ED25519_PUBLIC_KEY_SIZE 32
#define ED25519_SIGNATURE_SIZE 64

int iron_ed25519_verify(const u8 public_key[ED25519_PUBLIC_KEY_SIZE],
			const u8 signature[ED25519_SIGNATURE_SIZE],
			const void *message, size_t message_length);

#endif /* _IRONOS_ED25519_H */
