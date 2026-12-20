/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_SYSINFO_H
#define _IRONOS_SYSINFO_H

#include <kernel/types.h>
#include <ironos/syscall.h>

int sysinfo_fill(struct ironos_sysinfo *out);
int sysinfo_text(u64 op, const char *arg, char *buf, size_t size);

#endif