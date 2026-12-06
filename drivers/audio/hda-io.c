/* SPDX-License-Identifier: GPL-2.0 */
#include <kernel/types.h>

#include "hda-priv.h"

u8 hda_read8(u32 off)
{
	return *(volatile u8 *)(hda_mmio + off);
}

u16 hda_read16(u32 off)
{
	return *(volatile u16 *)(hda_mmio + off);
}

u32 hda_read32(u32 off)
{
	return *(volatile u32 *)(hda_mmio + off);
}

void hda_write8(u32 off, u8 val)
{
	*(volatile u8 *)(hda_mmio + off) = val;
}

void hda_write16(u32 off, u16 val)
{
	*(volatile u16 *)(hda_mmio + off) = val;
}

void hda_write32(u32 off, u32 val)
{
	*(volatile u32 *)(hda_mmio + off) = val;
}
