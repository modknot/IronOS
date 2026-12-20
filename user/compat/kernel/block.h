/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_BLOCK_H
#define _IRONOS_BLOCK_H
#include <kernel/types.h>
int block_ready(void);
u64 block_sectors(void);
int block_flush(void);
#endif
