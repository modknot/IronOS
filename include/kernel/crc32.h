/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_CRC32_H
#define _IRONOS_CRC32_H

#include <kernel/types.h>

u32 crc32_buf(const void *buf, u32 len);

#endif /* _IRONOS_CRC32_H */
