/* SPDX-License-Identifier: GPL-2.0 */
#include <kernel/types.h>

#include "hda-priv.h"

u8 hda_pcm[HDA_PCM_BYTES] __attribute__((aligned(4096)));

/*
 * Fill the cyclic buffer with a 1 kHz square wave.  48 kHz / 48 samples
 * per period gives exactly 1 kHz, and every sample is duplicated across
 * the two channels.
 */
void hda_pcm_fill(void)
{
	s16 *pcm = (s16 *)hda_pcm;
	u32 frames = HDA_PCM_BYTES / 4;
	u32 i;

	for (i = 0; i < frames; i++) {
		s16 sample = ((i / 24) & 1) ? 0x2800 : -0x2800;

		pcm[i * 2 + 0] = sample;
		pcm[i * 2 + 1] = sample;
	}
}
