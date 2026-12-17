/* SPDX-License-Identifier: GPL-2.0 */
/*
 * IronOS Boot Manager.  This is the firmware's BOOTX64.EFI.  It reads the
 * A/B manifest from the ESP, checks the kernel-written BOOTOK.BIN on the
 * data volume, and LoadImage/StartImage's the selected slot.  A trial slot
 * that does not confirm within two boots is rolled back to its predecessor.
 */
#include <kernel/crc32.h>
#include <kernel/string.h>
#include <kernel/types.h>

#include "uefi-boot.h"

#define MAN_MAGIC	"IRONMAN1"
#define MAN_VERSION	1u
#define MAN_CRC_OFF	28u
#define MAN_SIZE	512u
#define BOOT_MAGIC	"IRONBOOT"
#define BOOT_CRC_OFF	24u
#define MAX_KERNEL	(8u << 20)

static GUID devpath_guid = {
	0x09576e91, 0x6d3f, 0x11d2,
	{ 0x8e, 0x39, 0x00, 0xa0, 0xc9, 0x69, 0x72, 0x3b }
};

typedef struct {
	u8 type;
	u8 subtype;
	u16 length;
	CHAR16 path[1];
} FILEPATH_DP;

struct boot_manifest {
	char magic[8];
	u32 version;
	u32 seq;
	u8 active;
	u8 target;
	u8 previous;
	u8 confirmed;
	u8 attempts;
	u8 max_attempts;
	u16 reserved;
	u32 boot_id;
	u32 crc;
	u32 a_size;
	u32 b_size;
	u8 pad[MAN_SIZE - 40];
};

struct boot_marker {
	char magic[8];
	u8 slot;
	u8 pad[3];
	u32 version;
	u32 boot_id;
	u32 attempt;
	u32 crc;
	u8 pad2[MAN_SIZE - 28];
};

static EFI_SYSTEM_TABLE *g_st;
static EFI_BOOT_SERVICES *g_bs;
static EFI_HANDLE g_image;
static EFI_HANDLE g_esp_dev;
static EFI_HANDLE g_data_dev;
static EFI_BLOCK_IO_PROTOCOL *g_esp_block;
static EFI_BLOCK_IO_PROTOCOL *g_data_block;
static EFI_FILE_PROTOCOL *g_esp_root;
static EFI_FILE_PROTOCOL *g_data_root;
static struct boot_manifest g_man;

static CHAR16 *path_manifest_a = (CHAR16 *)L"IRONMAN.BIN";
static CHAR16 *path_manifest_b = (CHAR16 *)L"IRONMAN.BAK";
static CHAR16 *path_a = (CHAR16 *)L"\\EFI\\IRONOS\\A\\BOOTX64.EFI";
static CHAR16 *path_b = (CHAR16 *)L"\\EFI\\IRONOS\\B\\BOOTX64.EFI";
static CHAR16 *path_req = (CHAR16 *)L"BOOTREQ.CFG";
static CHAR16 *path_ok = (CHAR16 *)L"BOOTOK.BIN";

static GUID g_sfs_guid = {
	0x964e5b22, 0x6459, 0x11d2,
	{ 0x8e, 0x39, 0x00, 0xa0, 0xc9, 0x69, 0x72, 0x3b }
};
static GUID g_li_guid = {
	0x5b1b31a1, 0x9562, 0x11d2,
	{ 0x8e, 0x3f, 0x00, 0xa0, 0xc9, 0x69, 0x72, 0x3b }
};

static void out(CHAR16 *s)
{
	if (g_st && g_st->ConOut)
		g_st->ConOut->OutputString(g_st->ConOut, s);
}

static void puts_u16(const u16 *s)
{
	out((CHAR16 *)s);
}

static void put_ascii(const char *s)
{
	CHAR16 buf[128];
	int i = 0;

	while (*s && i < 127) {
		buf[i++] = (CHAR16)*s++;
	}
	buf[i] = 0;
	out(buf);
}

static void put_dec(u32 v)
{
	char buf[12];
	int i = 0;

	if (!v) {
		put_ascii("0");
		return;
	}
	while (v && i < 11) {
		buf[i++] = (char)('0' + v % 10);
		v /= 10;
	}
	while (i)
		put_ascii((char[]){ buf[--i], 0 });
}

static void put_slot(u8 slot)
{
	put_ascii(slot == 'B' ? "B" : "A");
}

static u32 manifest_crc(const struct boot_manifest *m)
{
	return crc32_buf(m, MAN_CRC_OFF);
}

static u32 marker_crc(const struct boot_marker *m)
{
	return crc32_buf(m, BOOT_CRC_OFF);
}

static int block_read_one(EFI_BLOCK_IO_PROTOCOL *b, u64 lba, void *buf)
{
	EFI_STATUS r;

	if (!b || !b->Media || b->Media->BlockSize != 512)
		return -1;
	r = b->ReadBlocks(b, b->Media->MediaId, lba, 512, buf);
	return r == 0 ? 0 : -1;
}

static int block_write_one(EFI_BLOCK_IO_PROTOCOL *b, u64 lba, const void *buf)
{
	EFI_STATUS r;

	if (!b || !b->Media || b->Media->BlockSize != 512)
		return -1;
	r = b->WriteBlocks(b, b->Media->MediaId, lba, 512, buf);
	if (r == 0 && b->FlushBlocks)
		r = b->FlushBlocks(b);
	return r == 0 ? 0 : -1;
}

/* The last two sectors of each volume are outside the FAT data area:
 * ESP: [last-1] = manifest backup, [last] = manifest primary.
 * Data: [last-1] = BOOTREQ ASCII mailbox, [last] = BOOTOK marker. */
static int read_manifest_raw(struct boot_manifest *out)
{
	u8 a[MAN_SIZE], b[MAN_SIZE];
	struct boot_manifest *ma = (struct boot_manifest *)a;
	struct boot_manifest *mb = (struct boot_manifest *)b;
	u64 last;
	int have_a = 0, have_b = 0;

	if (!g_esp_block || !g_esp_block->Media)
		return -1;
	last = g_esp_block->Media->LastBlock;
	memset(a, 0, sizeof(a));
	memset(b, 0, sizeof(b));
	if (block_read_one(g_esp_block, last, a) == 0 &&
	    !memcmp(ma->magic, MAN_MAGIC, 8) && ma->version == MAN_VERSION &&
	    ma->crc == manifest_crc(ma))
		have_a = 1;
	if (last > 0 && block_read_one(g_esp_block, last - 1, b) == 0 &&
	    !memcmp(mb->magic, MAN_MAGIC, 8) && mb->version == MAN_VERSION &&
	    mb->crc == manifest_crc(mb))
		have_b = 1;
	if (!have_a && !have_b)
		return -1;
	if (have_a && (!have_b || ma->seq >= mb->seq))
		memcpy(out, ma, sizeof(*out));
	else
		memcpy(out, mb, sizeof(*out));
	return 0;
}

static int write_manifest_raw(struct boot_manifest *m)
{
	u8 buf[MAN_SIZE];
	u64 last;
	int r;

	if (!g_esp_block || !g_esp_block->Media)
		return -1;
	last = g_esp_block->Media->LastBlock;
	m->seq++;
	m->crc = manifest_crc(m);
	memset(buf, 0, sizeof(buf));
	memcpy(buf, m, sizeof(*m));
	r = block_write_one(g_esp_block, last, buf);
	if (r == 0 && last > 0)
		r = block_write_one(g_esp_block, last - 1, buf);
	return r;
}

static int read_marker_raw(struct boot_marker *out)
{
	u8 buf[MAN_SIZE];
	struct boot_marker *m = (struct boot_marker *)buf;
	u64 last;

	if (!g_data_block || !g_data_block->Media)
		return -1;
	last = g_data_block->Media->LastBlock - 2048;
	memset(buf, 0, sizeof(buf));
	if (block_read_one(g_data_block, last, buf) != 0)
		return -1;
	if (memcmp(m->magic, BOOT_MAGIC, 8) || m->version != 1 ||
	    m->crc != marker_crc(m))
		return -1;
	memcpy(out, m, sizeof(*out));
	return 0;
}

static EFI_FILE_PROTOCOL *open_file(EFI_FILE_PROTOCOL *root, CHAR16 *path,
				    u64 mode)
{
	EFI_FILE_PROTOCOL *file = 0;
	EFI_STATUS r;

	if (!root)
		return 0;
	r = root->Open(root, &file, path, mode, 0);
	if (r != 0)
		return 0;
	return file;
}

static GUID block_io_guid = {
	0x964e5b21, 0x6459, 0x11d2,
	{ 0x8e, 0x39, 0x00, 0xa0, 0xc9, 0x69, 0x72, 0x3b }
};

static int write_file(EFI_FILE_PROTOCOL *root, CHAR16 *path, const void *buf,
		      u32 size)
{
	EFI_FILE_PROTOCOL *file;
	u64 n = size;
	EFI_STATUS r;

	file = open_file(root, path, 1 | 2 | 0x8000000000000000ULL);
	if (!file)
		return -1;
	r = file->SetPosition(file, 0);
	if (r == 0)
		r = file->Write(file, &n, buf);
	if (r == 0)
		r = file->Flush(file);
	file->Close(file);
	return r == 0 ? 0 : -1;
}

static int read_manifest(EFI_FILE_PROTOCOL *root, struct boot_manifest *out)
{
	(void)root;
	return read_manifest_raw(out);
}

static int write_manifest(EFI_FILE_PROTOCOL *root, struct boot_manifest *m)
{
	(void)root;
	return write_manifest_raw(m);
}

static int read_marker(EFI_FILE_PROTOCOL *root, struct boot_marker *out)
{
	(void)root;
	return read_marker_raw(out);
}

static void default_manifest(struct boot_manifest *m)
{
	memset(m, 0, sizeof(*m));
	memcpy(m->magic, MAN_MAGIC, 8);
	m->version = MAN_VERSION;
	m->seq = 1;
	m->active = 'A';
	m->target = 'A';
	m->previous = 'A';
	m->confirmed = 1;
	m->max_attempts = 2;
	m->boot_id = 1;
}

static void print_manifest(const struct boot_manifest *m)
{
	put_ascii("A: ");
	put_ascii(m->active == 'A' ? "active" : "standby");
	put_ascii("  B: ");
	put_ascii(m->active == 'B' ? "active" : "standby");
	put_ascii("\r\n");
	put_ascii("target ");
	put_slot(m->target);
	put_ascii(m->confirmed ? " confirmed" : " trial");
	if (!m->confirmed) {
		put_ascii(" (attempt ");
		put_dec(m->attempts);
		put_ascii("/");
		put_dec(m->max_attempts);
		put_ascii(")");
	}
	put_ascii("\r\n");
}

static int find_volumes(void)
{
	EFI_HANDLE *handles = 0;
	u64 count = 0;
	FN_HANDLE_PROTOCOL hp = (FN_HANDLE_PROTOCOL)g_bs->HandleProtocol;
	FN_LOCATE_HANDLE_BUFFER lhb = (FN_LOCATE_HANDLE_BUFFER)g_bs->LocateHandleBuffer;
	EFI_LOADED_IMAGE *li = 0;
	u64 i;
	EFI_STATUS r;

	r = hp(g_image, &g_li_guid, (void **)&li);
	if (r == 0 && li && li->DeviceHandle) {
		EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *sfs = 0;

		g_esp_dev = li->DeviceHandle;
		if (hp(li->DeviceHandle, &block_io_guid, (void **)&g_esp_block) != 0)
			g_esp_block = 0;
		if (hp(li->DeviceHandle, &g_sfs_guid, (void **)&sfs) == 0 &&
		    sfs && sfs->OpenVolume(sfs, &g_esp_root) == 0)
			;
	}

	r = lhb(2, &g_sfs_guid, 0, &count, &handles);
	if (r != 0)
		return -1;

	for (i = 0; i < count; i++) {
		EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *sfs = 0;
		EFI_FILE_PROTOCOL *root = 0;
		EFI_FILE_PROTOCOL *probe;
		int used = 0;

		if (hp(handles[i], &g_sfs_guid, (void **)&sfs) != 0 || !sfs)
			continue;
		if (sfs->OpenVolume(sfs, &root) != 0 || !root)
			continue;

		probe = open_file(root, path_manifest_a, 1);
		if (!probe)
			probe = open_file(root, path_manifest_b, 1);
		if (probe) {
			probe->Close(probe);
			g_esp_root = root;
			g_esp_dev = handles[i];
			if (hp(g_esp_dev, &block_io_guid, (void **)&g_esp_block) != 0)
				g_esp_block = 0;
			used = 1;
		}

		probe = open_file(root, path_req, 1);
		if (!probe)
			probe = open_file(root, path_ok, 1);
		if (probe) {
			probe->Close(probe);
			g_data_root = root;
			g_data_dev = handles[i];
			if (hp(g_data_dev, &block_io_guid, (void **)&g_data_block) != 0)
				g_data_block = 0;
			used = 1;
		}
		if (!used)
			root->Close(root);
	}

	if (handles)
		((FN_FREE_POOL)g_bs->FreePool)(handles);
	{
		EFI_HANDLE *bh = 0;
		u64 bcount = 0;
		u64 j;
		u64 best = 0;
		EFI_BLOCK_IO_PROTOCOL *fallback = 0;
		EFI_STATUS sr = lhb(2, &block_io_guid, 0, &bcount, &bh);

		g_data_block = 0;
		if (sr == 0 && bh) {
			for (j = 0; j < bcount; j++) {
				EFI_BLOCK_IO_PROTOCOL *b = 0;
				u8 probe[512];
				u64 last;
				int valid = 0;

				if (hp(bh[j], &block_io_guid, (void **)&b) != 0 ||
				    !b || !b->Media || b->Media->BlockSize != 512)
					continue;
				last = b->Media->LastBlock;
				if (last > 2049 && block_read_one(b, last - 2049, probe) == 0 &&
				    !memcmp(probe, "slot=", 5))
					valid = 1;
				if (!valid && last > 2048 &&
				    block_read_one(b, last - 2048, probe) == 0 &&
				    !memcmp(probe, BOOT_MAGIC, 8))
					valid = 1;
				if (valid) {
					g_data_block = b;
					break;
				}
				if (last > best) {
					best = last;
					fallback = b;
				}
			}
			if (!g_data_block)
				g_data_block = fallback;
			((FN_FREE_POOL)g_bs->FreePool)(bh);
		}
	}
	return g_data_root ? 0 : -1;
}

static int write_request(u8 slot, u32 boot_id, u8 attempts)
{
	char text[96];
	u32 n = 0;

	text[n++] = 's'; text[n++] = 'l'; text[n++] = 'o'; text[n++] = 't';
	text[n++] = '=';
	text[n++] = (slot == 'B') ? 'B' : 'A';
	text[n++] = '\n';
	text[n++] = 'b'; text[n++] = 'o'; text[n++] = 'o'; text[n++] = 't';
	text[n++] = '_'; text[n++] = 'i'; text[n++] = 'd'; text[n++] = '=';
	{
		char tmp[12];
		int t = 0;
		u32 v = boot_id;

		if (!v) tmp[t++] = '0';
		while (v && t < 11) {
			tmp[t++] = (char)('0' + v % 10);
			v /= 10;
		}
		while (t)
			text[n++] = tmp[--t];
	}
	text[n++] = '\n';
	text[n++] = 'a'; text[n++] = 't'; text[n++] = 't'; text[n++] = 'e';
	text[n++] = 'm'; text[n++] = 'p'; text[n++] = 't'; text[n++] = '=';
	{
		char tmp[12];
		int t = 0;
		u8 v = attempts;

		if (!v) tmp[t++] = '0';
		while (v && t < 11) {
			tmp[t++] = (char)('0' + v % 10);
			v /= 10;
		}
		while (t)
			text[n++] = tmp[--t];
	}
	text[n++] = '\n';
	text[n] = 0;
	{
		u8 raw[512];
		u64 last;

		if (g_data_block && g_data_block->Media) {
			last = g_data_block->Media->LastBlock;
			memset(raw, 0, sizeof(raw));
			memcpy(raw, text, n);
			if (last > 2049 && block_write_one(g_data_block, last - 2049, raw) == 0)
				return 0;
		}
	}
	return write_file(g_data_root, path_req, text, n);
}

static u16 path_chars(CHAR16 *s)
{
	u16 n = 0;

	while (s[n])
		n++;
	return n;
}

static EFI_DEVICE_PATH *kernel_device_path(CHAR16 *path)
{
	EFI_DEVICE_PATH *base = 0;
	EFI_DEVICE_PATH *dp;
	u8 *p;
	u32 base_len = 0;
	u32 chars = path_chars(path);
	u32 node_len = sizeof(EFI_DEVICE_PATH) + (chars + 1) * 2;
	u32 total;
	EFI_STATUS r;

	r = ((FN_HANDLE_PROTOCOL)g_bs->HandleProtocol)(g_esp_dev, &devpath_guid,
						       (void **)&base);
	if (r != 0 || !base)
		return 0;
	while (base_len < 0x10000) {
		u16 len = base[0].Length[0] | (base[0].Length[1] << 8);

		if (!len)
			return 0;
		if (base[0].Type == 0x7f)
			break;
		base_len += len;
		base = (EFI_DEVICE_PATH *)((u8 *)base + len);
	}
	if (!base_len)
		return 0;

	total = base_len + node_len + sizeof(EFI_DEVICE_PATH);
	dp = 0;
	r = ((FN_ALLOCATE_POOL)g_bs->AllocatePool)(2, total, (void **)&dp);
	if (r != 0 || !dp)
		return 0;
	p = (u8 *)dp;
	memcpy(p, (u8 *)base - base_len, base_len);
	p += base_len;
	((FILEPATH_DP *)p)->type = 4;
	((FILEPATH_DP *)p)->subtype = 4;
	((FILEPATH_DP *)p)->length = (u16)node_len;
	memcpy(p + sizeof(EFI_DEVICE_PATH), path, (chars + 1) * 2);
	p += node_len;
	((EFI_DEVICE_PATH *)p)->Type = 0x7f;
	((EFI_DEVICE_PATH *)p)->SubType = 0xff;
	((EFI_DEVICE_PATH *)p)->Length[0] = 4;
	((EFI_DEVICE_PATH *)p)->Length[1] = 0;
	return dp;
}

static void boot_slot(u8 slot)
{
	CHAR16 *path = (slot == 'B') ? path_b : path_a;
	EFI_HANDLE child = 0;
	EFI_DEVICE_PATH *dp = 0;
	EFI_STATUS r;
	void *exit_data = 0;
	u64 exit_size = 0;

	put_ascii("boot: loading slot ");
	put_slot(slot);
	put_ascii("\r\n");

	dp = kernel_device_path(path);
	if (!dp) {
		put_ascii("boot: invalid device path\r\n");
		return;
	}
	r = g_bs->LoadImage(0, g_image, dp, 0, 0, &child);
	((FN_FREE_POOL)g_bs->FreePool)(dp);
	if (r != 0) {
		put_ascii("boot: LoadImage failed ");
		put_dec((u32)r);
		put_ascii("\r\n");
		return;
	}
	put_ascii("boot: StartImage\r\n");
	r = g_bs->StartImage(child, &exit_size, &exit_data);
	put_ascii("boot: StartImage returned\r\n");
}

static u8 menu(const struct boot_manifest *m)
{
	int i;
	u8 target = m->target;

	put_ascii("\r\nIronOS Boot Manager\r\n");
	print_manifest(m);
	put_ascii("Press A, B, R to change target; booting in 3 seconds\r\n");

	for (i = 0; i < 30; i++) {
		EFI_INPUT_KEY key;
		EFI_STATUS r;

		r = g_st->ConIn->ReadKeyStroke(g_st->ConIn, &key);
		if (r == 0) {
			if (key.UnicodeChar == 'A' || key.UnicodeChar == 'a')
				target = 'A';
			if (key.UnicodeChar == 'B' || key.UnicodeChar == 'b')
				target = 'B';
			if (key.UnicodeChar == 'R' || key.UnicodeChar == 'r')
				target = m->previous;
		}
		((FN_STALL)g_bs->Stall)(100000);
	}
	return target;
}

static int confirm_trial(void)
{
	struct boot_marker marker;
	struct boot_manifest *m = &g_man;

	if (m->confirmed || m->target == m->active)
		return 0;
	if (!g_data_root && !g_data_block)
		return -1;
	if (read_marker(g_data_root, &marker) == 0 &&
	    marker.slot == m->target && marker.boot_id == m->boot_id) {
		u8 old_active = m->active;

		m->active = m->target;
		m->confirmed = 1;
		m->attempts = 0;
		m->previous = old_active;
		write_manifest(g_esp_root, m);
		put_ascii("boot: trial confirmed\r\n");
		return 0;
	}

	if (m->attempts + 1 > m->max_attempts) {
		m->target = m->previous;
		m->active = m->previous;
		m->confirmed = 1;
		m->attempts = 0;
		write_manifest(g_esp_root, m);
		put_ascii("boot: trial failed, rolled back\r\n");
	} else {
		m->attempts++;
		write_manifest(g_esp_root, m);
	}
	return 0;
}

EFI_STATUS __attribute__((ms_abi)) EfiMain(EFI_HANDLE image, EFI_SYSTEM_TABLE *st)
{
	u8 target;

	g_image = image;
	g_st = st;
	g_bs = st ? st->BootServices : 0;
	if (!g_bs || !st->ConOut)
		return 1;

	put_ascii("IronOS Boot Manager 0.2.0\r\n");
	find_volumes();
	if (read_manifest(g_esp_root, &g_man) < 0)
		default_manifest(&g_man);

	if (!g_data_root && !g_data_block)
		put_ascii("boot: data volume not found\r\n");

	confirm_trial();

	if (!g_man.confirmed && g_man.attempts >= g_man.max_attempts) {
		g_man.target = g_man.previous;
		g_man.active = g_man.previous;
		g_man.confirmed = 1;
		write_manifest(g_esp_root, &g_man);
	}

	target = menu(&g_man);
	if (target != g_man.target) {
		u8 old_active = g_man.active;

		g_man.target = target;
		g_man.active = target;
		g_man.confirmed = 1;
		g_man.attempts = 0;
		g_man.previous = old_active;
		write_manifest(g_esp_root, &g_man);
	}

	if (!g_man.boot_id)
		g_man.boot_id = g_man.seq + 1000;

	if (g_data_root)
		write_request(target, g_man.boot_id, g_man.attempts);

	boot_slot(target);

	/* If StartImage returned, the selected slot did not hand off.  Try
	 * the other slot once before returning to firmware. */
	if (g_data_root)
		write_request(target == 'A' ? 'B' : 'A', g_man.boot_id, 1);
	boot_slot(target == 'A' ? 'B' : 'A');
	return 1;
}
