/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_VNC_DES_H
#define _IRONOS_VNC_DES_H

#include <stdint.h>

void vnc_des_encrypt(const uint8_t key[8], const uint8_t in[8],
		     uint8_t out[8]);
void vnc_des_key_from_password(const char *password, uint8_t key[8]);

#endif
