/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Small persistent records that share the WAL-protected FAT volume:
 * BOOTREQ.CFG is written by the boot manager, BOOTOK.BIN by the kernel
 * once the desktop is live; USERDATA.TXT is the user-visible data file.
 */
#include <kernel/block.h>
#include <kernel/crc32.h>
#include <kernel/fat32.h>
#include <kernel/persist.h>
#include <kernel/printk.h>
#include <kernel/string.h>
#include <kernel/types.h>

#define BOOT_MAGIC	"IRONBOOT"
#define BOOT_VERSION	1u

struct boot_record {
	char magic[8];
	u8 slot;
	u8 pad0[3];
	u32 version;
	u32 boot_id;
	u32 attempt;
	u32 crc;
	u8 pad[512 - 28];
};

static u8 boot_buf[512] __attribute__((aligned(16)));
static char text_buf[4096];

static u32 parse_u32(const char *p)
{
	u32 v = 0;

	while (*p >= '0' && *p <= '9') {
		v = v * 10 + (u32)(*p - '0');
		p++;
	}
	return v;
}

static u32 boot_crc(const struct boot_record *r)
{
	return crc32_buf(r, 24);
}

int persist_user_write(const char *text)
{
	if (!fat32_ready())
		return -1;
	if (fat32_write(PERSIST_USER_PATH, text, (u32)strlen(text)) < 0)
		return -1;
	return block_flush();
}

int persist_user_read(char *buf, u32 max)
{
	int n;

	if (!fat32_ready())
		return -1;
	n = fat32_read(PERSIST_USER_PATH, buf, max);
	return n;
}

u32 persist_boot_request(char *slot)
{
	u32 boot_id = 0;
	char *p;
	int n;

	if (slot)
		*slot = '-';
	if (!fat32_ready())
		return 0;
	memset(text_buf, 0, sizeof(text_buf));
	n = fat32_read(PERSIST_REQUEST_PATH, text_buf, sizeof(text_buf) - 1);
	if (n <= 0)
		return 0;
	text_buf[n] = 0;

	p = text_buf;
	while (*p) {
		if (!memcmp(p, "slot=", 5) && slot && p[5])
			*slot = p[5];
		if (!memcmp(p, "boot_id=", 8))
			boot_id = parse_u32(p + 8);
		while (*p && *p != '\n')
			p++;
		while (*p == '\n' || *p == '\r')
			p++;
	}

	return boot_id;
}

int persist_boot_mark(void)
{
	struct boot_record *r = (struct boot_record *)boot_buf;
	char slot = '-';
	u32 boot_id;
	u32 attempt;

	memset(boot_buf, 0, sizeof(boot_buf));
	boot_id = persist_boot_request(&slot);
	attempt = 0;

	memcpy(r->magic, BOOT_MAGIC, 8);
	r->slot = (u8)(slot == 'A' || slot == 'B' ? slot : '-');
	r->version = BOOT_VERSION;
	r->boot_id = boot_id;
	r->attempt = attempt;
	r->crc = boot_crc(r);

	if (!fat32_ready())
		return -1;
	if (fat32_write(PERSIST_BOOT_PATH, boot_buf, sizeof(boot_buf)) < 0)
		return -1;
	return block_flush() == 0 ? 0 : -1;
}

int persist_boot_info(char *buf, u32 max)
{
	struct boot_record *r = (struct boot_record *)boot_buf;
	int n;

	if (!fat32_ready())
		return -1;
	if (fat32_read(PERSIST_BOOT_PATH, boot_buf, sizeof(boot_buf)) < 0)
		return -1;
	if (memcmp(r->magic, BOOT_MAGIC, 8) || r->version != BOOT_VERSION ||
	    r->crc != boot_crc(r))
		return -1;

	n = snprintf(buf, max, "slot=%c boot_id=%u confirmed=1",
		     r->slot == 'A' || r->slot == 'B' ? (char)r->slot : '-',
		     (unsigned int)r->boot_id);
	return n;
}

static u8 crash_buf[1024];

int persist_crash_write(const char *msg)
{
	u32 len;

	if (!fat32_ready() || !msg)
		return -1;
	len = (u32)strlen(msg);
	if (len > sizeof(crash_buf) - 1)
		len = sizeof(crash_buf) - 1;
	memset(crash_buf, 0, sizeof(crash_buf));
	memcpy(crash_buf, msg, len);
	if (fat32_write(PERSIST_CRASH_PATH, crash_buf, sizeof(crash_buf)) < 0)
		return -1;
	return block_flush() == 0 ? 0 : -1;
}

int persist_crash_read(char *buf, u32 max)
{
	int n;

	if (!fat32_ready() || !buf || !max)
		return -1;
	if (max > sizeof(crash_buf))
		max = sizeof(crash_buf);
	n = fat32_read(PERSIST_CRASH_PATH, crash_buf, max);
	if (n <= 0)
		return -1;
	memcpy(buf, crash_buf, (size_t)n);
	if ((u32)n >= max)
		n = (int)max - 1;
	buf[n] = 0;
	return n;
}

int persist_crash_clear(void)
{
	u8 empty[16];

	memset(empty, 0, sizeof(empty));
	if (!fat32_ready())
		return -1;
	if (fat32_write(PERSIST_CRASH_PATH, empty, sizeof(empty)) < 0)
		return -1;
	return block_flush() == 0 ? 0 : -1;
}
