/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Fixed-size persistent ring in IRONLOG.BIN.  Every append rewrites the
 * whole 8 KiB file through the WAL-protected FAT writer, so the in-file
 * header and entry CRCs always describe one consistent generation.
 */
#include <ironos/io/storage.h>
#include <ironos/io/crypto.h>
#include <ironos/io/storage.h>
#include <ironos/io/persist.h>
#include <ironos/io/print.h>
#include <ironos/io/string.h>
#include <ironos/io/types.h>
#include <stdarg.h>

#define LOG_MAGIC	"IRON"
#define LOG_VERSION	1u
#define LOG_ENTRIES	64u
#define LOG_ENTRY_SIZE	96u
#define LOG_HEADER_SIZE	64u
#define LOG_HEAD_OFF	8u
#define LOG_COUNT_OFF	12u
#define LOG_SEQ_OFF	16u
#define LOG_CRC_OFF	20u

static u8 log_buf[PERSIST_LOG_BYTES] __attribute__((aligned(16)));
static int log_ready;

static u32 header_crc(const u8 *p)
{
	return crc32_buf(p, LOG_CRC_OFF);
}

static u32 entry_crc(const u8 *p)
{
	return crc32_buf(p, LOG_ENTRY_SIZE - 4);
}

static void log_header_write(void)
{
	u32 crc;

	memcpy(log_buf, LOG_MAGIC, 4);
	{
		u32 version = LOG_VERSION;

		memcpy(log_buf + 4, &version, 4);
	}
	crc = header_crc(log_buf);
	memcpy(log_buf + LOG_CRC_OFF, &crc, 4);
}

static int log_parse(void)
{
	u32 version;
	u32 crc;
	u32 head;
	u32 count;

	if (memcmp(log_buf, LOG_MAGIC, 4))
		return -1;
	memcpy(&version, log_buf + 4, 4);
	memcpy(&head, log_buf + LOG_HEAD_OFF, 4);
	memcpy(&count, log_buf + LOG_COUNT_OFF, 4);
	memcpy(&crc, log_buf + LOG_CRC_OFF, 4);
	if (version != LOG_VERSION || head >= LOG_ENTRIES || count > LOG_ENTRIES)
		return -1;
	if (crc != header_crc(log_buf))
		return -1;
	return 0;
}

int persist_log_init(void)
{
	u32 head = 0;
	u32 count = 0;
	u32 seq = 0;
	u32 version = LOG_VERSION;

	log_ready = 0;
	memset(log_buf, 0, sizeof(log_buf));
	if (!fat32_ready())
		return -1;
	if (fat32_read(PERSIST_LOG_PATH, log_buf, sizeof(log_buf)) < 0 ||
	    log_parse() < 0) {
		memset(log_buf, 0, sizeof(log_buf));
		memcpy(log_buf, LOG_MAGIC, 4);
		memcpy(log_buf + 4, &version, 4);
		memcpy(log_buf + LOG_HEAD_OFF, &head, 4);
		memcpy(log_buf + LOG_COUNT_OFF, &count, 4);
		memcpy(log_buf + LOG_SEQ_OFF, &seq, 4);
		log_header_write();
		if (fat32_write(PERSIST_LOG_PATH, log_buf, sizeof(log_buf)) < 0)
			return -1;
		(void)block_flush();
	}
	log_ready = 1;
	io_print("persist: log ring ready at %s\n", PERSIST_LOG_PATH);
	return 0;
}

int persist_log_write(const char *fmt, ...)
{
	va_list ap;
	char text[80];
	u32 head;
	u32 count;
	u32 seq;
	u32 crc;
	u8 *e;

	if (!log_ready)
		return -1;
	if (log_parse() < 0) {
		io_print("persist: log header invalid, append skipped\n");
		return -1;
	}

	memcpy(&head, log_buf + LOG_HEAD_OFF, 4);
	memcpy(&count, log_buf + LOG_COUNT_OFF, 4);
	memcpy(&seq, log_buf + LOG_SEQ_OFF, 4);
	seq++;

	va_start(ap, fmt);
	vsnprintf(text, sizeof(text), fmt, ap);
	va_end(ap);

	e = log_buf + LOG_HEADER_SIZE + (u32)head * LOG_ENTRY_SIZE;
	memset(e, 0, LOG_ENTRY_SIZE);
	memcpy(e, &seq, 4);
	{
		u32 len = (u32)strlen(text);

		memcpy(e + 4, &len, 4);
		memcpy(e + 8, text, len > 80 ? 80 : len);
	}
	crc = entry_crc(e);
	memcpy(e + LOG_ENTRY_SIZE - 4, &crc, 4);

	head = (head + 1) % LOG_ENTRIES;
	if (count < LOG_ENTRIES)
		count++;
	memcpy(log_buf + LOG_HEAD_OFF, &head, 4);
	memcpy(log_buf + LOG_COUNT_OFF, &count, 4);
	memcpy(log_buf + LOG_SEQ_OFF, &seq, 4);
	log_header_write();

	if (fat32_write(PERSIST_LOG_PATH, log_buf, sizeof(log_buf)) < 0) {
		io_print("persist: log file write failed\n");
		return -1;
	}
	return block_flush();
}

int persist_log_lines(char *buf, u32 max)
{
	u32 head;
	u32 count;
	u32 start;
	u32 i;
	u32 used = 0;

	if (!log_ready || log_parse() < 0 || !max)
		return 0;
	memcpy(&head, log_buf + LOG_HEAD_OFF, 4);
	memcpy(&count, log_buf + LOG_COUNT_OFF, 4);
	start = (head + LOG_ENTRIES - count) % LOG_ENTRIES;

	for (i = 0; i < count && used + 100 < max; i++) {
		u32 idx = (start + i) % LOG_ENTRIES;
		u8 *e = log_buf + LOG_HEADER_SIZE + idx * LOG_ENTRY_SIZE;
		u32 seq;
		u32 len;
		u32 crc;
		char *line = buf + used;
		int n;

		if (entry_crc(e) != *(u32 *)(e + LOG_ENTRY_SIZE - 4))
			continue;
		memcpy(&seq, e, 4);
		memcpy(&len, e + 4, 4);
		if (len > 80)
			len = 80;
		n = snprintf(line, max - used, "[%u] %s\n",
			     (unsigned int)seq, (char *)(e + 8));
		if (n <= 0)
			break;
		used += (u32)n;
	}

	return (int)used;
}
