/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_EXT2_H
#define _IRONOS_EXT2_H

#include <kernel/types.h>

int ext2_mount_all(void);
int ext2_wal_ready(void);
u32 ext2_wal_generation(void);
u32 ext2_wal_recovered(void);

#endif /* _IRONOS_EXT2_H */
