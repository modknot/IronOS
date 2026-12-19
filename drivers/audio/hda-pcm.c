/* SPDX-License-Identifier: GPL-2.0 */
#include <kernel/types.h>

#include "hda-priv.h"

u8 hda_pcm[HDA_PCM_BYTES] __attribute__((aligned(4096)));
int hda_volume_percent = 70;

s16 hda_pcm_scale(s16 sample)
{
	s32 value = (s32)sample * hda_volume_percent / 100;

	if (value > 32767)
		value = 32767;
	if (value < -32768)
		value = -32768;
	return (s16)value;
}

/*
 * Fill the cyclic buffer with a 1 kHz square wave.  48 kHz / 48 samples
 * per period gives exactly 1 kHz, and every sample is duplicated across
 * the two channels.
 */
void hda_pcm_fill(void)
{
	s16 *pcm = (s16 *)hda_pcm;
	u32 frames = HDA_PCM_BYTES / 4;
	s32 volume = hda_volume_percent;
	u32 i;

	for (i = 0; i < frames; i++) {
		s16 sample = ((i / 24) & 1) ? 0x2800 : -0x2800;
		s32 scaled = (s32)sample * volume / 100;

		if (scaled > 32767)
			scaled = 32767;
		if (scaled < -32768)
			scaled = -32768;
		sample = (s16)scaled;
		pcm[i * 2 + 0] = sample;
		pcm[i * 2 + 1] = sample;
	}
}
