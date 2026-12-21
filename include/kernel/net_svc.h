/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_NET_SVC_H
#define _IRONOS_NET_SVC_H

#include <kernel/types.h>

int netcmd_dispatch(const char *cmd, const char *arg, char *out, size_t outlen);

int net_fw_save(void);
int net_fw_load(void);
int net_nat_save(void);
int net_nat_load(void);

#endif