/* SPDX-License-Identifier: GPL-2.0 */
/*
 * PCM WAV playback over the HDA output stream.  The controller walks a
 * 16-period cyclic BDL; the loader fills the first 16 periods and then
 * replaces each period as LPIB reports it consumed.
 */
#include <kernel/errno.h>
#include <kernel/fs.h>
#include <kernel/hda.h>
#include <kernel/printk.h>
#include <kernel/string.h>
#include <kernel/timer.h>
#include <kernel/types.h>

#include "hda-priv.h"

#define WAV_OUT_RATE	48000u
#define WAV_OUT_FRAMES	(HDA_PERIOD_BYTES / 4)
#define WAV_SBUF_BYTES	2048u

struct wav_source {
	struct inode *inode;
	u64 data_off;
	u64 data_size;
	u32 channels;
	u32 rate;
	u32 bits;
	u32 frame_bytes;
	u64 read_off;
	u64 read_count;
	u64 cur_index;
	int cur_valid;
	int eof;
	s16 cur_l;
	s16 cur_r;
	u32 step_q16;
	u32 phase_q16;
	u8 sbuf[WAV_SBUF_BYTES];
	u32 sbuf_pos;
	u32 sbuf_len;
};

static int read_at(struct inode *inode, u64 off, void *buf, u32 len)
{
	u8 *out = buf;
	u32 done = 0;

	while (done < len) {
		ssize_t n = vfs_read(inode, out + done, len - done, off + done);

		if (n < 0)
			return (int)n;
		if (!n)
			return -EIO;
		done += (u32)n;
	}
	return 0;
}

static u16 rd16(const u8 *p)
{
	return (u16)(p[0] | ((u16)p[1] << 8));
}

static u32 rd32(const u8 *p)
{
	return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) |
	       ((u32)p[3] << 24);
}

struct wav_info {
	u64 data_off;
	u64 data_size;
	u32 format;
	u32 channels;
	u32 rate;
	u32 bits;
	u32 frame_bytes;
};

static int parse_wav(struct inode *inode, struct wav_info *info)
{
	u8 hdr[12];
	u8 chunk[8];
	u8 fmt[40];
	u8 subfmt[2];
	u64 off = 12;
	u64 file_size = inode->size;
	int have_fmt = 0;
	int have_data = 0;

	memset(info, 0, sizeof(*info));
	if (file_size < 12 || read_at(inode, 0, hdr, 12) < 0)
		return -EINVAL;
	if (memcmp(hdr, "RIFF", 4) || memcmp(hdr + 8, "WAVE", 4))
		return -EINVAL;

	while (off + 8 <= file_size) {
		u32 size;
		u64 next;

		if (read_at(inode, off, chunk, 8) < 0)
			return -EIO;
		size = rd32(chunk + 4);
		next = off + 8 + (u64)size + (size & 1);
		if (next < off || next > file_size)
			next = file_size;

		if (!memcmp(chunk, "fmt ", 4) && size >= 16) {
			u32 take = size > sizeof(fmt) ? sizeof(fmt) : size;

			if (read_at(inode, off + 8, fmt, take) < 0)
				return -EIO;
			info->format = rd16(fmt);
			info->channels = rd16(fmt + 2);
			info->rate = rd32(fmt + 4);
			info->frame_bytes = rd16(fmt + 12);
			info->bits = rd16(fmt + 14);
			if (info->format == 0xfffe && size >= 40) {
				if (read_at(inode, off + 8 + 24, subfmt,
					    2) < 0)
					return -EIO;
				info->format = rd16(subfmt);
			}
			have_fmt = 1;
		} else if (!memcmp(chunk, "data", 4)) {
			info->data_off = off + 8;
			info->data_size = size;
			have_data = 1;
		}

		if (have_fmt && have_data)
			break;
		off = next;
	}

	if (!have_fmt || !have_data)
		return -EINVAL;
	if (info->format != 1)
		return -ENOTSUP;
	if (info->channels != 1 && info->channels != 2)
		return -ENOTSUP;
	if (info->bits != 8 && info->bits != 16)
		return -ENOTSUP;
	if (!info->rate || info->rate < 4000 || info->rate > 192000)
		return -ENOTSUP;
	if (!info->frame_bytes ||
	    info->frame_bytes != info->channels * (info->bits / 8))
		return -EINVAL;
	if (info->data_off >= file_size)
		return -EINVAL;
	if (info->data_size > file_size - info->data_off)
		info->data_size = file_size - info->data_off;
	info->data_size -= info->data_size % info->frame_bytes;
	if (!info->data_size)
		return -EINVAL;
	return 0;
}

static int src_byte(struct wav_source *s, u8 *out)
{
	if (s->read_off >= s->data_size)
		return 0;
	if (s->sbuf_pos == s->sbuf_len) {
		u64 left = s->data_size - s->read_off;
		u32 want = left > sizeof(s->sbuf) ?
			   (u32)sizeof(s->sbuf) : (u32)left;
		int ret = read_at(s->inode, s->data_off + s->read_off,
				  s->sbuf, want);

		if (ret < 0)
			return ret;
		s->sbuf_pos = 0;
		s->sbuf_len = want;
	}
	*out = s->sbuf[s->sbuf_pos++];
	s->read_off++;
	return 1;
}

static int src_frame(struct wav_source *s, s16 *left, s16 *right)
{
	u8 raw[4];
	u32 i;
	u32 bytes = s->bits / 8;

	for (i = 0; i < s->frame_bytes; i++) {
		int ret = src_byte(s, &raw[i]);

		if (ret <= 0)
			return ret;
	}

	if (s->bits == 8) {
		s16 l = (s16)(((int)raw[0] - 128) << 8);
		s16 r = s->channels == 2 ?
			(s16)(((int)raw[1] - 128) << 8) : l;

		*left = l;
		*right = r;
	} else {
		s16 l = (s16)(raw[0] | ((u16)raw[1] << 8));
		s16 r = s->channels == 2 ?
			(s16)(raw[2] | ((u16)raw[3] << 8)) : l;

		*left = l;
		*right = r;
	}
	(void)bytes;
	return 1;
}

/*
 * Produce 1024 stereo frames at 48 kHz.  Sample-rate conversion is
 * nearest-frame using a 16.16 phase accumulator.  Returns 0 once the
 * source has no frames left.
 */
static int wav_fill_period(struct wav_source *s, u8 *out)
{
	s16 *pcm = (s16 *)out;
	u32 i;
	int produced = 0;

	for (i = 0; i < WAV_OUT_FRAMES; i++) {
		u64 want;
		s16 l = 0;
		s16 r = 0;

		if (s->eof) {
			pcm[i * 2 + 0] = 0;
			pcm[i * 2 + 1] = 0;
			continue;
		}

		want = s->phase_q16 >> 16;
		while (!s->cur_valid || s->cur_index < want) {
			int ret = src_frame(s, &s->cur_l, &s->cur_r);

			if (ret <= 0) {
				s->eof = 1;
				break;
			}
			s->cur_index = s->read_count++;
			s->cur_valid = 1;
		}

		if (!s->eof) {
			l = hda_pcm_scale(s->cur_l);
			r = hda_pcm_scale(s->cur_r);
			produced = 1;
		}
		pcm[i * 2 + 0] = l;
		pcm[i * 2 + 1] = r;
		s->phase_q16 += s->step_q16;
	}

	return s->eof ? 0 : produced;
}

int hda_set_volume(int percent)
{
	if (percent < 0)
		percent = 0;
	if (percent > 100)
		percent = 100;
	hda_volume_percent = percent;
	return hda_volume_percent;
}

int hda_volume(void)
{
	return hda_volume_percent;
}

int hda_play_file(const char *path)
{
	struct inode *inode;
	struct wav_info info;
	struct wav_source src;
	u64 stream_bytes = 0;
	u32 last_lpib = 0;
	u32 filled = 0;
	u32 refill_seq = 0;
	u32 i;
	int eof = 0;
	int ret;

	if (!hda_ready_flag || !hda_dac)
		return -ENODEV;
	if (!path || !*path)
		return -EINVAL;
	inode = vfs_lookup_path(path, ramfs_root());
	if (!inode)
		return -ENOENT;
	if (!S_ISREG(inode->mode))
		return -EINVAL;

	ret = parse_wav(inode, &info);
	if (ret < 0)
		return ret;

	memset(&src, 0, sizeof(src));
	src.inode = inode;
	src.data_off = info.data_off;
	src.data_size = info.data_size;
	src.channels = info.channels;
	src.rate = info.rate;
	src.bits = info.bits;
	src.frame_bytes = info.frame_bytes;
	src.step_q16 = (u32)(((u64)info.rate << 16) / WAV_OUT_RATE);

	memset(hda_pcm, 0, HDA_PCM_BYTES);
	for (i = 0; i < HDA_BDL_ENTRIES; i++) {
		ret = wav_fill_period(&src, hda_pcm + i * HDA_PERIOD_BYTES);
		filled++;
		if (!ret) {
			eof = 1;
			break;
		}
	}

	printk("hda: playing %s (%u Hz, %u-bit, %u ch)\n", path,
	       info.rate, info.bits, info.channels);

	hda_stream_close();
	if (hda_stream_open() < 0)
		return -EIO;

	for (;;) {
		u32 pos;
		u32 delta;
		u64 consumed;

		timer_delay_ms(1);
		pos = hda_stream_lpib();
		delta = pos >= last_lpib ? pos - last_lpib :
			pos + HDA_PCM_BYTES - last_lpib;
		if (delta > HDA_PCM_BYTES)
			delta = 0;
		last_lpib = pos;
		stream_bytes += delta;

		consumed = stream_bytes / HDA_PERIOD_BYTES;
		while (refill_seq < consumed && !eof) {
			u32 slot = refill_seq % HDA_BDL_ENTRIES;

			if (wav_fill_period(&src,
					    hda_pcm + slot * HDA_PERIOD_BYTES)) {
				/* More audio is queued; keep going. */
			} else {
				eof = 1;
			}
			filled++;
			refill_seq++;
		}

		if (eof && stream_bytes >= (u64)filled * HDA_PERIOD_BYTES)
			break;
	}

	hda_stream_close();
	printk("hda: playback done\n");
	return 0;
}