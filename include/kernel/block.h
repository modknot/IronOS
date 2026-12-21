/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_BLOCK_H
#define _IRONOS_BLOCK_H

#include <kernel/types.h>

#define BLOCK_SECTOR_SIZE 512
#define BLOCK_DEV_AHCI 0
#define BLOCK_DEV_USB 1
#define BLOCK_DEV_NVME 2

int block_init(void);
int block_ready(void);
u64 block_sectors(void);
int block_read(u64 lba, u32 count, void *buf);
int block_write(u64 lba, u32 count, const void *buf);
int block_flush(void);
int block_dev_ready(int dev);
u64 block_dev_sectors(int dev);
int block_dev_read(int dev, u64 lba, u32 count, void *buf);
int block_dev_write(int dev, u64 lba, u32 count, const void *buf);

#endif /* _IRONOS_BLOCK_H */
