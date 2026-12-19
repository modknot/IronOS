/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_HDA_PRIV_H
#define _IRONOS_HDA_PRIV_H

#include <kernel/types.h>

#include "hda-regs.h"
#include "hda-verbs.h"

#define HDA_RING_ENTRIES 256
#define HDA_MAX_WIDGETS  32
#define HDA_MAX_PATH     8
#define HDA_BDL_ENTRIES  16
#define HDA_PERIOD_BYTES 4096
#define HDA_PCM_BYTES    (HDA_BDL_ENTRIES * HDA_PERIOD_BYTES)
#define HDA_STREAM_TAG   1

struct hda_widget {
	u8 nid;
	u8 type;
	u8 conn_len;
	u8 conn_long;
	u8 conn[16];
	u32 cap;
	u32 pin_cap;
	u32 config;
};

struct hda_bdl_entry {
	u64 addr;
	u32 len;
	u32 flags;
} __attribute__((packed));

extern volatile u8 *hda_mmio;
extern u8 hda_codec_addr;
extern u8 hda_afg;
extern u8 hda_pin;
extern u8 hda_dac;
extern u32 hda_sd_base;
extern u8 hda_path[HDA_MAX_PATH];
extern int hda_path_len;
extern int hda_ready_flag;

extern struct hda_widget hda_widgets[HDA_MAX_WIDGETS];
extern int hda_widget_count;

extern struct hda_bdl_entry hda_bdl[HDA_BDL_ENTRIES];
extern u8 hda_pcm[HDA_PCM_BYTES];
extern int hda_volume_percent;

u8 hda_read8(u32 off);
u16 hda_read16(u32 off);
u32 hda_read32(u32 off);
void hda_write8(u32 off, u8 val);
void hda_write16(u32 off, u16 val);
void hda_write32(u32 off, u32 val);

int hda_verb(u8 nid, u16 verb, u8 payload, u32 *response);
void hda_set(u8 nid, u16 verb, u8 payload);
u32 hda_get_param(u8 nid, u8 param);
int hda_ring_init(void);

int hda_codec_probe(void);
int hda_codec_setup_output(void);

void hda_pcm_fill(void);
s16 hda_pcm_scale(s16 sample);
int hda_stream_play(u32 ms);
int hda_stream_open(void);
void hda_stream_close(void);
u32 hda_stream_lpib(void);
int hda_stream_is_running(void);

#endif /* _IRONOS_HDA_PRIV_H */
