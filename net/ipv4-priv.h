/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_IPV4_PRIV_H
#define _IRONOS_IPV4_PRIV_H

#include <kernel/types.h>

#define IP_REASS_MAX	4096

void ip_deliver(u32 src, u32 dst, u8 proto, const u8 *payload, u32 len);
int ip_frag_input(u32 src, u32 dst, u8 proto, u16 id, u16 frag,
		  const u8 *payload, u32 len);

#endif /* _IRONOS_IPV4_PRIV_H */
