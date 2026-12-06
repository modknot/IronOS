/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_BLOCK_H
#define _IRONOS_BLOCK_H

#include <kernel/types.h>

#define BLOCK_SECTOR_SIZE 512

int block_init(void);
int block_ready(void);
u64 block_sectors(void);
int block_read(u64 lba, u32 count, void *buf);
int block_write(u64 lba, u32 count, const void *buf);
int block_flush(void);

#endif /* _IRONOS_BLOCK_H */
