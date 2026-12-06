/* SPDX-License-Identifier: GPL-2.0 */
#include <kernel/crc32.h>
#include <kernel/types.h>

u32 crc32_buf(const void *buf, u32 len)
{
	const u8 *p = buf;
	u32 crc = 0xffffffffu;
	u32 i;
	int bit;

	for (i = 0; i < len; i++) {
		crc ^= p[i];
		for (bit = 0; bit < 8; bit++)
			crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1u)));
	}

	return ~crc;
}
