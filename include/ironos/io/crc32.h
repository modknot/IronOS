/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_CRC32_H
#define _IRONOS_CRC32_H

#include <ironos/io/types.h>

#define CRC32_INITIAL 0xffffffffu

u32 crc32_update(u32 crc, const void *buf, size_t len);
u32 crc32_finish(u32 crc);
u32 crc32_buf(const void *buf, u32 len);

#endif /* _IRONOS_CRC32_H */
