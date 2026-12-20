/* SPDX-License-Identifier: GPL-2.0 */
#include <ironos/io/crypto.h>
#include <ironos/io/types.h>

u32 crc32_update(u32 crc, const void *buf, size_t len)
{
	const u8 *p = buf;
	size_t i;
	int bit;

	for (i = 0; i < len; i++) {
		crc ^= p[i];
		for (bit = 0; bit < 8; bit++)
			crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1u)));
	}

	return crc;
}

u32 crc32_finish(u32 crc)
{
	return ~crc;
}

u32 crc32_buf(const void *buf, u32 len)
{
	return crc32_finish(crc32_update(CRC32_INITIAL, buf, len));
}
