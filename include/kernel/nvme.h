/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_NVME_H
#define _IRONOS_NVME_H

#include <kernel/types.h>

int nvme_init(void);
int nvme_ready(void);
u64 nvme_sectors(void);
int nvme_read(u64 lba, u32 count, void *buf);
int nvme_write(u64 lba, u32 count, const void *buf);
int nvme_flush(void);
void nvme_print_info(void);

#endif /* _IRONOS_NVME_H */
