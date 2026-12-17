/* SPDX-License-Identifier: GPL-2.0 */
/*
 * SETUP.EFI partitions a whole disk into a FAT32 ESP and an ext2 data
 * volume, formats both, writes the Boot Manager, both kernel slots and
 * the raw A/B manifest, then leaves the disk ready to boot.
 */
#include <asm/io.h>
#include <kernel/crc32.h>
#include <kernel/string.h>
#include <kernel/types.h>

#include "setup.h"
#include "uefi-boot.h"

#define MAN_MAGIC		"IRONMAN1"
#define MAN_VERSION		1U
#define MAN_CRC_OFF		28U
#define MAN_SIZE		512U
#define MAX_DISKS		9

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

static EFI_SYSTEM_TABLE *g_st;
static EFI_BOOT_SERVICES *g_bs;
static EFI_HANDLE g_image;

static GUID g_li_guid = {
	0x5b1b31a1, 0x9562, 0x11d2,
	{ 0x8e, 0x3f, 0x00, 0xa0, 0xc9, 0x69, 0x72, 0x3b }
};
static GUID g_block_guid = {
	0x964e5b21, 0x6459, 0x11d2,
	{ 0x8e, 0x39, 0x00, 0xa0, 0xc9, 0x69, 0x72, 0x3b }
};
static GUID g_dp_guid = {
	0x09576e91, 0x6d3f, 0x11d2,
	{ 0x8e, 0x39, 0x00, 0xa0, 0xc9, 0x69, 0x72, 0x3b }
};

static EFI_BLOCK_IO_PROTOCOL *g_boot_disk;
static u32 g_boot_media_id;
static int g_boot_have_media_id;
static u8 g_boot_prefix[256];
static u32 g_boot_prefix_len;

static void init_boot_medium(void)
{
	FN_HANDLE_PROTOCOL hp = (FN_HANDLE_PROTOCOL)g_bs->HandleProtocol;
	EFI_LOADED_IMAGE *li = 0;
	EFI_DEVICE_PATH *dp = 0;
	EFI_BLOCK_IO_PROTOCOL *bb = 0;
	EFI_HANDLE dev;
	u32 off = 0;

	if (hp(g_image, &g_li_guid, (void **)&li) != 0 || !li ||
	    !li->DeviceHandle)
		return;
	dev = li->DeviceHandle;
	if (hp(dev, &g_block_guid, (void **)&bb) == 0 && bb && bb->Media) {
		if (!bb->Media->LogicalPartition)
			g_boot_disk = bb;
		if (bb->Media->MediaId) {
			g_boot_media_id = bb->Media->MediaId;
			g_boot_have_media_id = 1;
		}
	}
	if (hp(dev, &g_dp_guid, (void **)&dp) != 0 || !dp)
		return;
	while (off + 4 <= sizeof(g_boot_prefix)) {
		EFI_DEVICE_PATH *n = (EFI_DEVICE_PATH *)((u8 *)dp + off);
		u32 len = (u32)n->Length[0] | ((u32)n->Length[1] << 8);

		if (len < 4 || off + len > sizeof(g_boot_prefix))
			break;
		if (n->Type == 0x7f)
			break;
		if (n->Type == 0x04)
			break;
		off += len;
	}
	if (off) {
		memcpy(g_boot_prefix, dp, off);
		g_boot_prefix_len = off;
	}
}

static int is_boot_medium(EFI_HANDLE handle, EFI_BLOCK_IO_PROTOCOL *b)
{
	FN_HANDLE_PROTOCOL hp = (FN_HANDLE_PROTOCOL)g_bs->HandleProtocol;
	EFI_DEVICE_PATH *dp = 0;

	if (b == g_boot_disk)
		return 1;
	if (g_boot_prefix_len &&
	    hp(handle, &g_dp_guid, (void **)&dp) == 0 && dp &&
	    memcmp(dp, g_boot_prefix, g_boot_prefix_len) == 0)
		return 1;
	if (!g_boot_disk && !g_boot_prefix_len && g_boot_have_media_id &&
	    b && b->Media && b->Media->MediaId == g_boot_media_id)
		return 1;
	return 0;
}

extern const u8 setup_kernel_start[];
extern const u8 setup_kernel_end[];
extern const u8 setup_bootmgr_start[];
extern const u8 setup_bootmgr_end[];

static void serial_init(void)
{
	outb(0x00, 0x3f8 + 1);
	outb(0x80, 0x3f8 + 3);
	outb(0x01, 0x3f8);
	outb(0x00, 0x3f8 + 1);
	outb(0x03, 0x3f8 + 3);
	outb(0xc7, 0x3f8 + 2);
	outb(0x0b, 0x3f8 + 4);
}

static void serial_putc(char c)
{
	u32 spins = 0;

	while (!(inb(0x3f8 + 5) & 0x20) && ++spins < 100000)
		;
	outb((u8)c, 0x3f8);
}

static void put_ascii(const char *s)
{
	CHAR16 buf[160];
	int i = 0;

	while (*s) {
		serial_putc(*s);
		if (i < 159)
			buf[i++] = (CHAR16)(u8)*s;
		s++;
	}
	buf[i] = 0;
	if (g_st && g_st->ConOut)
		g_st->ConOut->OutputString(g_st->ConOut, buf);
}

static void put_dec(u64 v)
{
	char b[24];
	int i = 0;

	if (!v) {
		put_ascii("0");
		return;
	}
	while (v && i < 23) {
		b[i++] = (char)('0' + v % 10);
		v /= 10;
	}
	while (i)
		put_ascii((char[]){ b[--i], 0 });
}


static int wait_key(EFI_INPUT_KEY *key)
{
	u32 spins = 0;

	if (!g_st || !g_st->ConIn)
		return -1;
	for (;;) {
		EFI_STATUS r = g_st->ConIn->ReadKeyStroke(g_st->ConIn, key);

		if (r == 0)
			return 0;
		((FN_STALL)g_bs->Stall)(100000);
		if (++spins > 6000)
			return -1;
	}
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

static int write_manifest(EFI_BLOCK_IO_PROTOCOL *disk, u64 esp_lba,
			  u64 esp_sectors, struct boot_manifest *m)
{
	u8 buf[MAN_SIZE];
	u64 last = esp_lba + esp_sectors - 1;

	m->crc = manifest_crc(m);
	memset(buf, 0, sizeof(buf));
	memcpy(buf, m, sizeof(*m));
	if (setup_block_write(disk, last, buf, sizeof(buf)) < 0)
		return -1;
	if (setup_block_write(disk, last - 1, buf, sizeof(buf)) < 0)
		return -1;
	return 0;
}

static int find_disks(EFI_BLOCK_IO_PROTOCOL **disks)
{
	EFI_HANDLE *handles = 0;
	u64 count = 0;
	FN_HANDLE_PROTOCOL hp = (FN_HANDLE_PROTOCOL)g_bs->HandleProtocol;
	FN_LOCATE_HANDLE_BUFFER lhb =
		(FN_LOCATE_HANDLE_BUFFER)g_bs->LocateHandleBuffer;
	FN_FREE_POOL free_pool = (FN_FREE_POOL)g_bs->FreePool;
	u64 i;
	int n = 0;

	if (lhb(2, &g_block_guid, 0, &count, &handles) != 0 || !handles)
		return 0;
	init_boot_medium();
	for (i = 0; i < count && n < MAX_DISKS; i++) {
		EFI_BLOCK_IO_PROTOCOL *b = 0;
		EFI_BLOCK_IO_MEDIA *md;
		int j;

		if (hp(handles[i], &g_block_guid, (void **)&b) != 0 ||
		    !b || !b->Media)
			continue;
		md = b->Media;
		if (!md->MediaPresent || md->LogicalPartition ||
		    md->ReadOnly || md->BlockSize != SETUP_SECTOR_SIZE)
			continue;
		if (is_boot_medium(handles[i], b))
			continue;
		for (j = 0; j < n; j++)
			if (disks[j] == b)
				break;
		if (j == n)
			disks[n++] = b;
	}
	if (free_pool && handles)
		free_pool(handles);
	return n;
}

static void print_disk(u64 sectors, int removable)
{
	u64 mib = sectors / 2048;

	put_dec(mib);
	put_ascii(" MiB");
	put_ascii(removable ? " removable" : " fixed");
}

static int install_disk(EFI_BLOCK_IO_PROTOCOL *disk)
{
	EFI_BLOCK_IO_MEDIA *md = disk->Media;
	u64 total = md->LastBlock + 1;
	u64 esp_lba = SETUP_ESP_LBA;
	u64 esp_sectors = SETUP_ESP_SECTORS;
	u64 ext2_lba = esp_lba + esp_sectors;
	u64 ext2_sectors = total - ext2_lba;
	u64 kernel_size = (u64)(setup_kernel_end - setup_kernel_start);
	u64 bootmgr_size = (u64)(setup_bootmgr_end - setup_bootmgr_start);
	struct boot_manifest m;

	if (total < SETUP_MIN_DISK_SECTORS) {
		put_ascii("SETUP: disk too small, need at least 129 MiB\r\n");
		return 1;
	}
	if (ext2_sectors > 0xffffffffULL - ext2_lba) {
		u64 unused = ext2_sectors - (0xffffffffULL - ext2_lba);

		put_ascii("SETUP: MBR limit reached, ");
		put_dec(unused >> 11);
		put_ascii(" MiB beyond 2 TiB will be unused\r\n");
		ext2_sectors = 0xffffffffULL - ext2_lba;
	}
	if (ext2_sectors < SETUP_EXT2_MIN_SECTORS) {
		put_ascii("SETUP: not enough room for the ext2 volume\r\n");
		return 1;
	}

	put_ascii("Partitioning MBR: ESP ");
	put_dec(esp_sectors / 2048);
	put_ascii(" MiB at LBA ");
	put_dec(esp_lba);
	put_ascii(", ext2 at LBA ");
	put_dec(ext2_lba);
	put_ascii("\r\n");
	if (setup_write_mbr(disk, esp_lba, esp_sectors, ext2_lba,
			    ext2_sectors) < 0) {
		put_ascii("SETUP: MBR write failed\r\n");
		return 1;
	}

	put_ascii("Formatting FAT32 ESP...\r\n");
	if (setup_format_fat32(disk, esp_lba, esp_sectors,
			       setup_bootmgr_start, bootmgr_size,
			       setup_kernel_start, kernel_size) < 0) {
		put_ascii("SETUP: FAT32 format failed\r\n");
		return 1;
	}

	put_ascii("Formatting ext2 data volume...\r\n");
	if (setup_format_ext2(disk, ext2_lba, ext2_sectors) < 0) {
		put_ascii("SETUP: ext2 format failed\r\n");
		return 1;
	}

	put_ascii("Writing A/B boot manifest...\r\n");
	make_manifest(&m, 1, 'A', 'A', 'A', 1);
	m.a_size = (u32)kernel_size;
	m.b_size = (u32)kernel_size;
	if (write_manifest(disk, esp_lba, esp_sectors, &m) < 0) {
		put_ascii("SETUP: manifest write failed\r\n");
		return 1;
	}
	if (setup_disk_flush(disk) < 0) {
		put_ascii("SETUP: disk flush failed\r\n");
		return 1;
	}
	return 0;
}

EFI_STATUS __attribute__((ms_abi)) EfiMain(EFI_HANDLE image,
					   EFI_SYSTEM_TABLE *st)
{
	EFI_BLOCK_IO_PROTOCOL *disks[MAX_DISKS];
	EFI_INPUT_KEY key;
	int count;
	int chosen;

	g_image = image;
	g_st = st;
	g_bs = st ? st->BootServices : 0;
	if (!g_bs || !st->ConOut)
		return 1;
	serial_init();

	put_ascii("IronOS SETUP 0.3.0\r\n");
	put_ascii("Automatic partition and format installer\r\n\r\n");
	count = find_disks(disks);
	if (!count) {
		put_ascii("SETUP: no writable 512-byte-sector disk found\r\n");
		return 1;
	}

	put_ascii("Disks:\r\n");
	for (int i = 0; i < count; i++) {
		put_ascii("  ");
		put_dec((u64)i + 1);
		put_ascii(": ");
		print_disk(disks[i]->Media->LastBlock + 1,
			   disks[i]->Media->Removable);
		if (disks[i]->Media->LastBlock + 1 < SETUP_MIN_DISK_SECTORS)
			put_ascii(" (too small)");
		put_ascii("\r\n");
	}
	put_ascii("\r\nSelect target disk (1-9, 0=cancel): ");
	if (wait_key(&key) < 0 || key.UnicodeChar < '1' ||
	    key.UnicodeChar > '9') {
		put_ascii("\r\nSETUP: cancelled\r\n");
		return 1;
	}
	chosen = key.UnicodeChar - '1';
	if (chosen >= count) {
		put_ascii("\r\nSETUP: invalid disk\r\n");
		return 1;
	}
	put_ascii("\r\nTarget: ");
	print_disk(disks[chosen]->Media->LastBlock + 1,
		   disks[chosen]->Media->Removable);
	put_ascii("\r\nALL DATA ON THIS DISK WILL BE ERASED.\r\n");
	put_ascii("Press Y to partition and format, any other key cancels: ");
	if (wait_key(&key) < 0 ||
	    (key.UnicodeChar != 'Y' && key.UnicodeChar != 'y')) {
		put_ascii("\r\nSETUP: cancelled\r\n");
		return 1;
	}
	put_ascii("\r\n\r\n");
	if (install_disk(disks[chosen]) != 0)
		return 1;
	put_ascii("\r\nSETUP completed. Reboot and boot from the target disk.\r\n");
	return 0;
}