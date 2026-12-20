/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_X25519_H
#define _IRONOS_X25519_H

#include <kernel/types.h>

int iron_x25519_scalarmult(u8 out[32], const u8 scalar[32],
			   const u8 point[32]);
void iron_x25519_base(u8 out[32], const u8 scalar[32]);

#endif /* _IRONOS_X25519_H */