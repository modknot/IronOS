/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_WAL_H
#define _IRONOS_WAL_H

#include <kernel/types.h>

#define WAL_RESERVE_SECTORS	2048
#define WAL_MAX_SECTORS		4096

int wal_init(void);
int wal_ready(void);
int wal_begin(void);
int wal_commit(void);
int wal_abort(void);
int wal_write_sector(u64 lba, const void *data);
u32 wal_generation(void);
u32 wal_recovered(void);

#endif /* _IRONOS_WAL_H */
