/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_USER_IO_INTERNAL_H
#define _IRONOS_USER_IO_INTERNAL_H

struct io_sysinfo;

extern struct io_sysinfo io_si_cache;
void io_sysinfo_refresh(void);
void io_sysinfo_expire(void);

#endif
