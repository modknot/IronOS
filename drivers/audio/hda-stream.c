/* SPDX-License-Identifier: GPL-2.0 */
#include <kernel/printk.h>
#include <kernel/timer.h>
#include <kernel/types.h>

#include "hda-priv.h"

struct hda_bdl_entry hda_bdl[HDA_BDL_ENTRIES] __attribute__((aligned(128)));

static void hda_stream_stop(void)
{
	u32 ctl = hda_read32(hda_sd_base + HDA_SD_CTL);

	hda_write32(hda_sd_base + HDA_SD_CTL, ctl & ~HDA_SD_RUN);
	timer_delay_ms(1);
	hda_write32(hda_sd_base + HDA_SD_CTL, HDA_SD_RESET);
	timer_delay_ms(1);
}

static int hda_stream_start(void)
{
	u64 bdl_addr = (u64)(uintptr_t)hda_bdl;
	u32 i;

	/* Reset the descriptor and clear any stale completion status. */
	hda_write32(hda_sd_base + HDA_SD_CTL,
		    hda_read32(hda_sd_base + HDA_SD_CTL) &
		    ~(HDA_SD_RESET | HDA_SD_RUN));
	hda_write8(hda_sd_base + HDA_SD_STS, 0x1c);
	hda_write32(hda_sd_base + HDA_SD_CTL, HDA_SD_RESET);
	timer_delay_ms(1);

	for (i = 0; i < HDA_BDL_ENTRIES; i++) {
		hda_bdl[i].addr = (u64)(uintptr_t)
			(hda_pcm + i * HDA_PERIOD_BYTES);
		hda_bdl[i].len = HDA_PERIOD_BYTES;
		hda_bdl[i].flags = (i == HDA_BDL_ENTRIES - 1) ? 1 : 0;
	}

	hda_write32(hda_sd_base + HDA_SD_BDLPL, (u32)bdl_addr);
	hda_write32(hda_sd_base + HDA_SD_BDLPU, (u32)(bdl_addr >> 32));
	hda_write32(hda_sd_base + HDA_SD_CBL, HDA_PCM_BYTES);
	hda_write16(hda_sd_base + HDA_SD_LVI, HDA_BDL_ENTRIES - 1);

	/* Make the PCM and BDL stores visible before the DMA engine runs. */
	__asm__ volatile("sfence" ::: "memory");

	/* Leave reset, enable completion and start the DMA engine. */
	hda_write32(hda_sd_base + HDA_SD_CTL,
		    HDA_SD_TAG | HDA_SD_IOCE | HDA_SD_RUN);
	timer_delay_ms(20);

	printk("hda: stream ctl %08x sts %02x lpib %u cbl %u lvi %u\n",
	       hda_read32(hda_sd_base + HDA_SD_CTL),
	       hda_read8(hda_sd_base + HDA_SD_STS),
	       hda_read32(hda_sd_base + HDA_SD_LPIB),
	       hda_read32(hda_sd_base + HDA_SD_CBL),
	       hda_read16(hda_sd_base + HDA_SD_LVI));
	printk("hda: bdl %x pcm %x first %x len %u\n",
	       (u32)bdl_addr, (u32)(uintptr_t)hda_pcm,
	       (u32)hda_bdl[0].addr, hda_bdl[0].len);

	if (!(hda_read32(hda_sd_base + HDA_SD_CTL) & HDA_SD_RUN)) {
		printk("hda: stream failed to start, ctl %08x sts %02x\n",
		       hda_read32(hda_sd_base + HDA_SD_CTL),
		       hda_read8(hda_sd_base + HDA_SD_STS));
		return -1;
	}

	return 0;
}

int hda_stream_play(u32 ms)
{
	hda_pcm_fill();
	hda_stream_stop();
	if (hda_stream_start() < 0)
		return -1;

	timer_delay_ms(ms);
	printk("hda: beep lpib %u sts %02x\n",
	       hda_read32(hda_sd_base + HDA_SD_LPIB),
	       hda_read8(hda_sd_base + HDA_SD_STS));
	hda_stream_stop();
	return 0;
}
