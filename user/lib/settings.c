// SPDX-License-Identifier: GPL-2.0
/*
 * Two CRC-protected slots in /iron/cfg/settings.bin.  The FAT32 copy at
 * /disk/SETTINGS.CFG stays readable for older images; saves prefer the
 * ext2 configuration volume whenever it is mounted.
 */
#include <ironos/io/fs.h>
#include <ironos/io/crypto.h>
#include <ironos/io/persist.h>
#include <ironos/io/print.h>
#include <ironos/io/string.h>
#include <ironos/io/storage.h>
#include <ironos/io/types.h>

#define CFG_MAGIC	"IRONCFG2"
#define CFG_VERSION	3u
#define CFG_SLOT_SIZE	2048u
#define CFG_DATA_OFF	32u
#define CFG_CRC_OFF	(CFG_DATA_OFF + sizeof(struct iron_settings))
#define CFG_SUM_SIZE	(CFG_CRC_OFF + 4u)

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

static int read_file_all(const char *path, u8 *buf, size_t len)
{
	long h = io_file_open(path, IO_OPEN_READ);
	long n;

	if (h < 0)
		return -1;
	n = io_file_read(h, buf, len);
	io_file_close(h);
	if (n != (long)len)
		return -1;
	return 0;
}

static int write_file_all(const char *path, const u8 *buf, size_t len)
{
	long h;
	long n;

	io_mkdir("/iron/cfg");
	h = io_file_open(path, IO_OPEN_WRITE | IO_OPEN_CREATE | IO_OPEN_TRUNC);
	if (h < 0)
		return -1;
	n = io_file_write(h, buf, len);
	io_fsync(h);
	io_file_close(h);
	if (n != (long)len)
		return -1;
	return 0;
}

static const char *primary_path(void)
{
	struct io_stat st;

	if (io_stat("/iron", &st) == 0 && IO_IS_DIR(st.mode))
		return PERSIST_SETTINGS_FILE;
	return 0;
}

int persist_settings_load(struct iron_settings *out)
{
	u32 seq;
	int slot;
	const char *path = primary_path();
	int ok = 0;

	if (path && read_file_all(path, cfg_buf, sizeof(cfg_buf)) == 0 &&
	    find_newest(&seq, &slot, out) == 0) {
		io_print("settings: loaded slot %d seq %u from %s\n", slot,
			 (unsigned int)seq, path);
		return 0;
	}
	if (fat32_ready() &&
	    fat32_read(PERSIST_SETTINGS_PATH, cfg_buf, sizeof(cfg_buf)) >= 0 &&
	    find_newest(&seq, &slot, out) == 0) {
		io_print("settings: loaded slot %d seq %u from %s\n", slot,
			 (unsigned int)seq, PERSIST_SETTINGS_PATH);
		return 0;
	}
	(void)ok;
	return -1;
}

int persist_settings_save(const struct iron_settings *in)
{
	u32 seq = 0;
	int slot = 0;
	const char *path = primary_path();
	u32 crc;
	struct iron_settings tmp;
	int have_old = 0;

	if (!path)
		return -1;
	io_print("settings: save begin\n");
	if (read_file_all(path, cfg_buf, sizeof(cfg_buf)) == 0)
		have_old = find_newest(&seq, &slot, &tmp) == 0;
	if (!have_old && fat32_ready() &&
	    fat32_read(PERSIST_SETTINGS_PATH, cfg_buf, sizeof(cfg_buf)) >= 0)
		have_old = find_newest(&seq, &slot, &tmp) == 0;
	if (!have_old) {
		memset(cfg_buf, 0, sizeof(cfg_buf));
		seq = 1;
		slot = 0;
	} else {
		seq++;
		slot = slot ? 0 : 1;
	}

	u8 *p = cfg_buf + slot * CFG_SLOT_SIZE;

	memset(p, 0, CFG_SLOT_SIZE);
	memcpy(p, CFG_MAGIC, 8);
	{
		u32 version = CFG_VERSION;
		u32 len = sizeof(*in);

		memcpy(p + 8, &version, 4);
		memcpy(p + 12, &seq, 4);
		memcpy(p + 16, &len, 4);
	}
	memcpy(p + CFG_DATA_OFF, in, sizeof(*in));
	crc = slot_crc(p);
	memcpy(p + CFG_CRC_OFF, &crc, 4);

	if (write_file_all(PERSIST_SETTINGS_TMP, cfg_buf, sizeof(cfg_buf)) < 0)
		return -1;
	if (write_file_all(path, cfg_buf, sizeof(cfg_buf)) < 0)
		return -1;
	io_unlink(PERSIST_SETTINGS_TMP);

	memset(cfg_buf, 0, sizeof(cfg_buf));
	if (read_file_all(path, cfg_buf, sizeof(cfg_buf)) < 0)
		return -1;
	{
		u32 rseq;
		int rslot;

		if (find_newest(&rseq, &rslot, &tmp) < 0 || rseq != seq ||
		    rslot != slot || memcmp(&tmp, in, sizeof(tmp)))
			return -1;
	}
	io_print("settings: saved slot %d seq %u to %s\n", slot,
		 (unsigned int)seq, path);
	return 0;
}

int persist_settings_erase(void)
{
	const char *path = primary_path();
	int r = -1;

	if (path) {
		memset(cfg_buf, 0, sizeof(cfg_buf));
		r = write_file_all(path, cfg_buf, sizeof(cfg_buf));
	}
	if (fat32_ready()) {
		memset(cfg_buf, 0, sizeof(cfg_buf));
		if (fat32_write(PERSIST_SETTINGS_PATH, cfg_buf, sizeof(cfg_buf)) >= 0)
			r = block_flush();
	}
	return r;
}
