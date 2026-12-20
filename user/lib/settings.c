/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Two 2048-byte slots in SETTINGS.CFG.  A save reads both slots, picks the
 * inactive one, bumps the sequence and writes the whole file.  The WAL in
 * fs/persist/wal.c makes the FAT metadata update atomic; even without a
 * journal one of the two CRC-protected slots is still readable.
 */
#include <ironos/io/storage.h>
#include <ironos/io/crypto.h>
#include <ironos/io/storage.h>
#include <ironos/io/persist.h>
#include <ironos/io/print.h>
#include <ironos/io/string.h>
#include <ironos/io/types.h>

#define CFG_MAGIC	"IRONCFG1"
#define CFG_VERSION	1u
#define CFG_SLOT_SIZE	2048u
#define CFG_DATA_OFF	20u
#define CFG_CRC_OFF	36u

static u8 cfg_buf[PERSIST_SETTINGS_BYTES] __attribute__((aligned(16)));

static u32 slot_crc(const u8 *p)
{
	return crc32_buf(p, CFG_CRC_OFF);
}

static int slot_valid(const u8 *p, u32 *seq, struct iron_settings *out)
{
	u32 version;
	u32 len;
	u32 crc;

	if (memcmp(p, CFG_MAGIC, 8))
		return 0;
	memcpy(&version, p + 8, 4);
	memcpy(seq, p + 12, 4);
	memcpy(&len, p + 16, 4);
	memcpy(&crc, p + CFG_CRC_OFF, 4);
	if (version != CFG_VERSION || len != sizeof(struct iron_settings))
		return 0;
	if (crc != slot_crc(p))
		return 0;
	memcpy(out, p + CFG_DATA_OFF, sizeof(*out));
	return 1;
}

static int find_newest(u32 *seq_out, int *slot_out, struct iron_settings *out)
{
	u32 seq0 = 0, seq1 = 0;
	struct iron_settings s0, s1;
	int v0, v1;

	v0 = slot_valid(cfg_buf, &seq0, &s0);
	v1 = slot_valid(cfg_buf + CFG_SLOT_SIZE, &seq1, &s1);
	if (!v0 && !v1)
		return -1;

	if (v1 && (!v0 || seq1 > seq0)) {
		*seq_out = seq1;
		*slot_out = 1;
		*out = s1;
	} else {
		*seq_out = seq0;
		*slot_out = 0;
		*out = s0;
	}
	return 0;
}

int persist_settings_load(struct iron_settings *out)
{
	u32 seq;
	int slot;

	if (!fat32_ready())
		return -1;
	if (fat32_read(PERSIST_SETTINGS_PATH, cfg_buf, sizeof(cfg_buf)) < 0)
		return -1;
	if (find_newest(&seq, &slot, out) < 0)
		return -1;

	io_print("settings: loaded slot %d seq %u from %s\n", slot,
	       (unsigned int)seq, PERSIST_SETTINGS_PATH);
	return 0;
}

int persist_settings_save(const struct iron_settings *in)
{
	u32 seq = 0;
	int slot = 0;
	int old;
	u32 crc;
	struct iron_settings tmp;

	if (!fat32_ready())
		return -1;
	io_print("settings: save begin\n");
	if (fat32_read(PERSIST_SETTINGS_PATH, cfg_buf, sizeof(cfg_buf)) < 0)
		memset(cfg_buf, 0, sizeof(cfg_buf));

	if (find_newest(&seq, &slot, &tmp) == 0) {
		/* Reuse the newer sequence number; the destination is the other
		 * slot so an interrupted write never destroys the live copy. */
		seq++;
		slot = slot ? 0 : 1;
	} else {
		seq = 1;
		slot = 0;
		memset(cfg_buf, 0, sizeof(cfg_buf));
	}

	memset(cfg_buf + slot * CFG_SLOT_SIZE, 0, CFG_SLOT_SIZE);
	memcpy(cfg_buf + slot * CFG_SLOT_SIZE, CFG_MAGIC, 8);
	{
		u32 version = CFG_VERSION;
		u32 len = sizeof(*in);

		memcpy(cfg_buf + slot * CFG_SLOT_SIZE + 8, &version, 4);
		memcpy(cfg_buf + slot * CFG_SLOT_SIZE + 12, &seq, 4);
		memcpy(cfg_buf + slot * CFG_SLOT_SIZE + 16, &len, 4);
	}
	memcpy(cfg_buf + slot * CFG_SLOT_SIZE + CFG_DATA_OFF, in, sizeof(*in));
	crc = slot_crc(cfg_buf + slot * CFG_SLOT_SIZE);
	memcpy(cfg_buf + slot * CFG_SLOT_SIZE + CFG_CRC_OFF, &crc, 4);

	old = fat32_write(PERSIST_SETTINGS_PATH, cfg_buf, sizeof(cfg_buf));
	if (old < 0)
		return -1;
	if (block_flush() < 0)
		return -1;

	/* Read back through the VFS path, not the cached buffer. */
	memset(cfg_buf, 0, sizeof(cfg_buf));
	if (fat32_read(PERSIST_SETTINGS_PATH, cfg_buf, sizeof(cfg_buf)) < 0)
		return -1;
	{
		u32 rseq;
		int rslot;
		struct iron_settings tmp;

		if (find_newest(&rseq, &rslot, &tmp) < 0 || rseq != seq ||
		    rslot != slot || memcmp(&tmp, in, sizeof(tmp)))
			return -1;
	}

	io_print("settings: saved slot %d seq %u to %s\n", slot,
	       (unsigned int)seq, PERSIST_SETTINGS_PATH);
	return 0;
}

int persist_settings_erase(void)
{
	if (!fat32_ready())
		return -1;
	memset(cfg_buf, 0, sizeof(cfg_buf));
	if (fat32_write(PERSIST_SETTINGS_PATH, cfg_buf, sizeof(cfg_buf)) < 0)
		return -1;
	return block_flush();
}
