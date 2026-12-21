/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_AUDIT_H
#define _IRONOS_AUDIT_H

#include <kernel/types.h>

#define AUDIT_AUTH 1
#define AUDIT_PERM 2
#define AUDIT_POWER 3
#define AUDIT_NET 4
#define AUDIT_EVENTS_MAX 64
#define AUDIT_DETAIL_MAX 64

void audit_log(u8 type, u32 uid, u32 pid, int result, const char *detail);
int audit_format(char *out, size_t outlen);
void audit_clear(void);
u32 audit_event_count(void);

#endif /* _IRONOS_AUDIT_H */
