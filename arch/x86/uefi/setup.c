/* SPDX-License-Identifier: GPL-2.0 */
/*
 * SETUP.EFI installs the embedded kernel pair and Boot Manager into a
 * FAT32 ESP.  It does not create partitions; the target volume must already
 * exist.  The data volume is only used for the raw boot marker/request.
 */
#include <kernel/crc32.h>
#include <kernel/printk.h>
#include <kernel/string.h>
#include <kernel/types.h>

#include "uefi-boot.h"

#define EFI_FILE_MODE_READ	1ULL
#define EFI_FILE_MODE_WRITE	2ULL
#define EFI_FILE_MODE_CREATE	0x8000000000000000ULL
#define EFI_FILE_DIRECTORY	0x10
#define MAN_MAGIC		"IRONMAN1"
#define MAN_VERSION		1U
#define BOOT_MAGIC		"IRONBOOT"
#define MAN_CRC_OFF		28U
#define MAN_SIZE		512U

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

extern const u8 setup_kernel_start[];
extern const u8 setup_kernel_end[];
extern const u8 setup_bootmgr_start[];
extern const u8 setup_bootmgr_end[];

static EFI_SYSTEM_TABLE *g_st;
static EFI_BOOT_SERVICES *g_bs;
static EFI_HANDLE g_image;

static GUID g_sfs_guid = {
	0x964e5b22, 0x6459, 0x11d2,
	{ 0x8e, 0x39, 0x00, 0xa0, 0xc9, 0x69, 0x72, 0x3b }
};
static GUID g_li_guid = {
	0x5b1b31a1, 0x9562, 0x11d2,
	{ 0x8e, 0x3f, 0x00, 0xa0, 0xc9, 0x69, 0x72, 0x3b }
};
static GUID g_block_guid = {
	0x964e5b21, 0x6459, 0x11d2,
	{ 0x8e, 0x39, 0x00, 0xa0, 0xc9, 0x69, 0x72, 0x3b }
};

static void out(CHAR16 *s)
{
	if (g_st && g_st->ConOut)
		g_st->ConOut->OutputString(g_st->ConOut, s);
}

static void put_ascii(const char *s)
{
	CHAR16 buf[160];
	int i = 0;

	while (*s && i < 159)
		buf[i++] = (CHAR16)*s++;
	buf[i] = 0;
	out(buf);
}

static void put_dec(u32 v)
{
	char b[12];
	int i = 0;

	if (!v) {
		put_ascii("0");
		return;
	}
	while (v && i < 11) {
		b[i++] = (char)('0' + v % 10);
		v /= 10;
	}
	while (i)
		put_ascii((char[]){ b[--i], 0 });
}

static EFI_FILE_PROTOCOL *open_path(EFI_FILE_PROTOCOL *root, CHAR16 *path,
				    u64 mode, u64 attr)
{
	EFI_FILE_PROTOCOL *file = 0;

	if (!root)
		return 0;
	if (root->Open(root, &file, path, mode, attr) != 0)
		return 0;
	return file;
}

static int ensure_dir(EFI_FILE_PROTOCOL *root, CHAR16 *path)
{
	EFI_FILE_PROTOCOL *dir;

	dir = open_path(root, path, EFI_FILE_MODE_READ, 0);
	if (dir) {
		dir->Close(dir);
		return 0;
	}
	dir = open_path(root, path,
			EFI_FILE_MODE_READ | EFI_FILE_MODE_WRITE |
			EFI_FILE_MODE_CREATE, EFI_FILE_DIRECTORY);
	if (!dir)
		return -1;
	dir->Close(dir);
	return 0;
}

static int write_file(EFI_FILE_PROTOCOL *root, CHAR16 *path,
		      const u8 *buf, u64 size)
{
	EFI_FILE_PROTOCOL *file;
	EFI_FILE_PROTOCOL *old;
	u64 done = 0;

	old = open_path(root, path, EFI_FILE_MODE_READ | EFI_FILE_MODE_WRITE, 0);
	if (old) {
		(void)old->Delete(old);
		old = 0;
	}
	file = open_path(root, path, EFI_FILE_MODE_READ | EFI_FILE_MODE_WRITE |
			 EFI_FILE_MODE_CREATE, 0);
	if (!file) {
		put_ascii("SETUP: file open failed\r\n");
		return -1;
	}
	if (file->SetPosition)
		(void)file->SetPosition(file, 0);

	while (done < size) {
		u64 chunk = size - done;
		EFI_STATUS r;

		if (chunk > 4096)
			chunk = 4096;
		r = file->Write(file, &chunk, buf + done);
		if (r != 0) {
			put_ascii("SETUP: file write status ");
			put_dec((u32)r);
			put_ascii(" after ");
			put_dec((u32)done);
			put_ascii(" bytes\r\n");
			break;
		}
		if (!chunk) {
			put_ascii("SETUP: file write returned zero\r\n");
			break;
		}
		done += chunk;
	}

	if (done == size) {
		if (file->Flush)
			(void)file->Flush(file);
	}
	file->Close(file);
	return done == size ? 0 : -1;
}

static int block_write(EFI_BLOCK_IO_PROTOCOL *b, u64 lba, const void *buf)
{
	if (!b || !b->Media || b->Media->BlockSize != 512)
		return -1;
	if (b->WriteBlocks(b, b->Media->MediaId, lba, 512, buf) != 0)
		return -1;
	if (b->FlushBlocks)
		(void)b->FlushBlocks(b);
	return 0;
}

static u32 manifest_crc(const struct boot_manifest *m)
{
	return crc32_buf(m, MAN_CRC_OFF);
}

static void make_manifest(struct boot_manifest *m, u32 seq, u8 active,
			  u8 target, u8 previous, u8 confirmed)
{
	memset(m, 0, sizeof(*m));
	memcpy(m->magic, MAN_MAGIC, 8);
	m->version = MAN_VERSION;
	m->seq = seq;
	m->active = active;
	m->target = target;
	m->previous = previous;
	m->confirmed = confirmed;
	m->max_attempts = 2;
	m->boot_id = seq + 1;
}

static int write_manifest(EFI_BLOCK_IO_PROTOCOL *b, struct boot_manifest *m,
			  EFI_FILE_PROTOCOL *root)
{
	u8 buf[MAN_SIZE];
	u64 last;

	if (!b || !b->Media)
		return -1;
	last = b->Media->LastBlock;
	m->crc = manifest_crc(m);
	memset(buf, 0, sizeof(buf));
	memcpy(buf, m, sizeof(*m));
	if (block_write(b, last, buf) < 0)
		return -1;
	if (last > 0)
		(void)block_write(b, last - 1, buf);
	(void)root;
	return 0;
}

static int write_marker(EFI_BLOCK_IO_PROTOCOL *b, u8 slot, u32 boot_id,
			EFI_FILE_PROTOCOL *root)
{
	struct boot_marker marker;
	char request[512];
	u8 buf[MAN_SIZE];
	u64 last;
	int n;

	if (!b || !b->Media)
		return -1;
	memset(&marker, 0, sizeof(marker));
	memcpy(marker.magic, BOOT_MAGIC, 8);
	marker.slot = slot;
	marker.version = 1;
	marker.boot_id = boot_id;
	marker.attempt = 0;
	marker.crc = crc32_buf(&marker, 24);

	memset(request, 0, sizeof(request));
	n = snprintf(request, sizeof(request),
		     "slot=%c\nboot_id=%u\nattempt=0\n", (char)slot,
		     (unsigned int)boot_id);
	if (n < 0)
		return -1;

	memset(buf, 0, sizeof(buf));
	memcpy(buf, &marker, sizeof(marker));
	last = b->Media->LastBlock;
	if (last > 2049 && block_write(b, last - 2049, request) < 0)
		return -1;
	if (last > 2048)
		(void)block_write(b, last - 2048, buf);
	(void)root;
	return 0;
}

static void wait_key(EFI_INPUT_KEY *key)
{
	if (!g_st || !g_st->ConIn)
		return;
	while (g_st->ConIn->ReadKeyStroke(g_st->ConIn, key) != 0)
		((FN_STALL)g_bs->Stall)(100000);
}

static int choose_volume(EFI_HANDLE *handles, u64 count, const char *prompt)
{
	EFI_INPUT_KEY key;
	(void)handles;
	(void)count;
	put_ascii(prompt);
	put_ascii(" (press 1-9, 0=cancel)\r\n");
	wait_key(&key);
	if (key.UnicodeChar >= '1' && key.UnicodeChar <= '9')
		return key.UnicodeChar - '1';
	return -1;
}

EFI_STATUS __attribute__((ms_abi)) EfiMain(EFI_HANDLE image, EFI_SYSTEM_TABLE *st)
{
	EFI_HANDLE *handles = 0;
	u64 count = 0;
	EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *sfs_t[9];
	EFI_FILE_PROTOCOL *roots[9];
	EFI_BLOCK_IO_PROTOCOL *blocks[9];
	EFI_LOADED_IMAGE *li = 0;
	FN_HANDLE_PROTOCOL hp;
	FN_LOCATE_HANDLE_BUFFER lhb;
	FN_FREE_POOL free_pool;
	u64 i;
	int target;
	int data;
	u64 kernel_size;
	u64 bootmgr_size;
	struct boot_manifest m;
	EFI_STATUS r;

	g_image = image;
	g_st = st;
	g_bs = st ? st->BootServices : 0;
	if (!g_bs || !st->ConOut)
		return 1;

	put_ascii("IronOS SETUP.EFI\r\n");
	put_ascii("This writes A/B kernels and Boot Manager to an existing FAT32 ESP.\r\n");
	put_ascii("It does not partition or format a disk.\r\n\r\n");

	hp = (FN_HANDLE_PROTOCOL)g_bs->HandleProtocol;
	lhb = (FN_LOCATE_HANDLE_BUFFER)g_bs->LocateHandleBuffer;
	free_pool = (FN_FREE_POOL)g_bs->FreePool;
	if (hp(g_image, &g_li_guid, (void **)&li) == 0)
		;
	if (lhb(2, &g_sfs_guid, 0, &count, &handles) != 0 || !handles)
		return 1;
	if (count > 9)
		count = 9;

	for (i = 0; i < count; i++) {
		sfs_t[i] = 0;
		roots[i] = 0;
		blocks[i] = 0;
		(void)hp(handles[i], &g_sfs_guid, (void **)&sfs_t[i]);
		if (!sfs_t[i] || sfs_t[i]->OpenVolume(sfs_t[i], &roots[i]) != 0)
			roots[i] = 0;
		(void)hp(handles[i], &g_block_guid, (void **)&blocks[i]);
		put_dec((u32)(i + 1));
		put_ascii(": ");
		if (blocks[i] && blocks[i]->Media)
			put_dec((u32)(blocks[i]->Media->LastBlock >> 11));
		else
			put_ascii("?");
		put_ascii(" MiB\r\n");
	}
	if (free_pool && handles)
		free_pool(handles);

	target = choose_volume(0, 0, "\r\nTarget ESP");
	if (target < 0 || target >= (int)count || !roots[target]) {
		put_ascii("SETUP: cancelled or invalid target\r\n");
		return 1;
	}

	put_ascii("\r\nCreating directories\r\n");
	if (ensure_dir(roots[target], (CHAR16 *)L"EFI") < 0 ||
	    ensure_dir(roots[target], (CHAR16 *)L"EFI\\IRONOS") < 0 ||
	    ensure_dir(roots[target], (CHAR16 *)L"EFI\\IRONOS\\A") < 0 ||
	    ensure_dir(roots[target], (CHAR16 *)L"EFI\\IRONOS\\B") < 0 ||
	    ensure_dir(roots[target], (CHAR16 *)L"EFI\\BOOT") < 0) {
		put_ascii("SETUP: cannot create EFI directories\r\n");
		return 1;
	}

	kernel_size = (u64)(setup_kernel_end - setup_kernel_start);
	bootmgr_size = (u64)(setup_bootmgr_end - setup_bootmgr_start);
	put_ascii("Writing A kernel: ");
	put_dec((u32)kernel_size);
	put_ascii(" bytes\r\n");
	if (write_file(roots[target], (CHAR16 *)L"EFI\\IRONOS\\A\\BOOTX64.EFI",
		       setup_kernel_start, kernel_size) < 0 ||
	    write_file(roots[target], (CHAR16 *)L"EFI\\IRONOS\\B\\BOOTX64.EFI",
		       setup_kernel_start, kernel_size) < 0) {
		put_ascii("SETUP: kernel write failed\r\n");
		return 1;
	}
	put_ascii("Writing Boot Manager\r\n");
	if (write_file(roots[target], (CHAR16 *)L"EFI\\BOOT\\BOOTX64.EFI",
		       setup_bootmgr_start, bootmgr_size) < 0) {
		put_ascii("SETUP: Boot Manager write failed\r\n");
		return 1;
	}

	make_manifest(&m, 1, 'A', 'A', 'A', 1);
	m.a_size = (u32)kernel_size;
	m.b_size = (u32)kernel_size;
	if (write_manifest(blocks[target], &m, roots[target]) < 0)
		put_ascii("SETUP: raw manifest write failed (files are still installed)\r\n");
	else
		put_ascii("SETUP: A/B manifest written\r\n");

	put_ascii("\r\nData volume");
	data = choose_volume(0, 0, " (FAT data disk)");
	if (data >= 0 && data < (int)count && blocks[data]) {
		if (write_marker(blocks[data], 'A', 2, roots[data]) < 0)
			put_ascii("SETUP: data marker write failed\r\n");
		else
			put_ascii("SETUP: data marker written\r\n");
	} else {
		put_ascii("SETUP: no data marker written\r\n");
	}

	put_ascii("\r\nSETUP completed.  Eject/reconnect the target and boot it.\r\n");
	return 0;
}
