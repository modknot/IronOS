/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_TLS_H
#define _IRONOS_TLS_H

#include <kernel/types.h>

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

#endif /* _IRONOS_TLS_H */