/* SPDX-License-Identifier: GPL-2.0 */
#include <kernel/printk.h>
#include <kernel/timer.h>
#include <kernel/types.h>

#include "hda-priv.h"

struct hda_bdl_entry hda_bdl[HDA_BDL_ENTRIES] __attribute__((aligned(128)));

void hda_stream_close(void)
{
	u32 ctl = hda_read32(hda_sd_base + HDA_SD_CTL);

	if (!(ctl & HDA_SD_RUN) && (ctl & HDA_SD_RESET))
		return;
	hda_write32(hda_sd_base + HDA_SD_CTL, ctl & ~HDA_SD_RUN);
	timer_delay_ms(1);
	hda_write32(hda_sd_base + HDA_SD_CTL, HDA_SD_RESET);
	timer_delay_ms(1);
}

int hda_stream_open(void)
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
	timer_delay_ms(5);

	if (!(hda_read32(hda_sd_base + HDA_SD_CTL) & HDA_SD_RUN)) {
		printk("hda: stream failed to start, ctl %08x sts %02x\n",
		       hda_read32(hda_sd_base + HDA_SD_CTL),
		       hda_read8(hda_sd_base + HDA_SD_STS));
		return -1;
	}

	return 0;
}

u32 hda_stream_lpib(void)
{
	return hda_read32(hda_sd_base + HDA_SD_LPIB);
}

int hda_stream_is_running(void)
{
	return !!(hda_read32(hda_sd_base + HDA_SD_CTL) & HDA_SD_RUN);
}

int hda_stream_play(u32 ms)
{
	hda_pcm_fill();
	hda_stream_close();
	if (hda_stream_open() < 0)
		return -1;

	timer_delay_ms(ms);
	printk("hda: beep lpib %u sts %02x\n",
	       hda_stream_lpib(), hda_read8(hda_sd_base + HDA_SD_STS));
	hda_stream_close();
	return 0;
}