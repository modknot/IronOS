/* SPDX-License-Identifier: GPL-2.0 */
#include <kernel/printk.h>
#include <kernel/types.h>

#include "hda-priv.h"

static u8 hda_corb[HDA_RING_ENTRIES * 4] __attribute__((aligned(128)));
static u32 hda_rirb[HDA_RING_ENTRIES * 2] __attribute__((aligned(128)));

static void hda_delay(u32 loops)
{
	volatile u32 i;

	for (i = 0; i < loops; i++)
		__asm__ volatile("pause");
}

int hda_ring_init(void)
{
	u64 addr;
	u32 i;

	/* Stop both rings before reprogramming them. */
	hda_write8(HDA_CORBCTL, 0);
	hda_write8(HDA_RIRBCTL, 0);

	addr = (u64)(uintptr_t)hda_corb;
	hda_write32(HDA_CORBLBASE, (u32)addr);
	hda_write32(HDA_CORBUBASE, (u32)(addr >> 32));
	addr = (u64)(uintptr_t)hda_rirb;
	hda_write32(HDA_RIRBLBASE, (u32)addr);
	hda_write32(HDA_RIRBUBASE, (u32)(addr >> 32));

	hda_write8(HDA_CORBSIZE, 0x02);
	hda_write8(HDA_RIRBSIZE, 0x02);
	hda_write16(HDA_CORBWP, 0);
	hda_write16(HDA_CORBRP, HDA_CORBRP_RST);
	for (i = 0; i < 1000; i++) {
		if (hda_read16(HDA_CORBRP) & HDA_CORBRP_RST)
			break;
		hda_delay(2);
	}
	hda_write16(HDA_CORBRP, 0);
	for (i = 0; i < 1000; i++) {
		if (!(hda_read16(HDA_CORBRP) & 0x7fff))
			break;
		hda_delay(2);
	}

	hda_write16(HDA_RIRBWP, HDA_RIRBWP_RST);
	/*
	 * QEMU stops consuming CORB entries once RINTCNT responses have
	 * arrived.  A full byte keeps the probe batch flowing without an
	 * interrupt handler.
	 */
	hda_write16(HDA_RINTCNT, 0xff);
	hda_write8(HDA_CORBCTL, HDA_RING_RUN);
	hda_write8(HDA_RIRBCTL, HDA_RING_RUN);

	printk("hda: corb wp %u rirb wp %u corb rp %u\n",
	       hda_read16(HDA_CORBWP) & 0xff,
	       hda_read16(HDA_RIRBWP) & 0xff,
	       hda_read16(HDA_CORBRP) & 0xff);

	return 0;
}

int hda_verb(u8 nid, u16 verb, u8 payload, u32 *response)
{
	u16 wp = (hda_read16(HDA_CORBWP) + 1) & 0xff;
	u16 old_wp = hda_read16(HDA_RIRBWP) & 0xff;
	u32 cmd = ((u32)hda_codec_addr << 28) | ((u32)nid << 20) |
		  ((u32)(verb & 0xfff) << 8) | payload;
	u32 i;

	hda_corb[wp * 4 + 0] = (u8)cmd;
	hda_corb[wp * 4 + 1] = (u8)(cmd >> 8);
	hda_corb[wp * 4 + 2] = (u8)(cmd >> 16);
	hda_corb[wp * 4 + 3] = (u8)(cmd >> 24);
	hda_write16(HDA_CORBWP, wp);

	for (i = 0; i < 200000; i++) {
		u16 rwp = hda_read16(HDA_RIRBWP) & 0xff;

		if (rwp != old_wp) {
			u32 r = hda_rirb[rwp * 2];

			/*
			 * A few controllers write the first response at
			 * index one; if the current slot is empty, look at
			 * the preceding slot as a fallback.
			 */
			if (!r && rwp)
				r = hda_rirb[(rwp - 1) * 2];
			if (response)
				*response = r;
			return 0;
		}
		hda_delay(4);
	}

	return -1;
}

void hda_set(u8 nid, u16 verb, u8 payload)
{
	hda_verb(nid, verb, payload, 0);
}

u32 hda_get_param(u8 nid, u8 param)
{
	u32 value = 0;

	if (hda_verb(nid, HDA_VERB_PARAMETERS, param, &value) < 0)
		return 0xffffffff;

	return value;
}
