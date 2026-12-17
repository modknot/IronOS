/* SPDX-License-Identifier: GPL-2.0 */
#include <ironos/start.h>
#include <ironos/syscall.h>

#define WORK_FILE "/iron/work/crash.dat"
#define FAT_FILE "/disk/CRASHF.BIN"
#define WORK_SIZE 2048
#define FAT_SIZE 1024

static char work_buf[WORK_SIZE];
static char fat_buf[FAT_SIZE];

static size_t text_len(const char *text)
{
	size_t length = 0;

	while (text[length])
		length++;
	return length;
}

static void put_text(const char *text)
{
	(void)ironos_write(text, text_len(text));
}

static void put_number(long value)
{
	char digits[24];
	int count = 0;
	unsigned long number;

	if (value < 0) {
		put_text("-");
		number = (unsigned long)(-value);
	} else {
		number = (unsigned long)value;
	}
	if (!number) {
		(void)ironos_write("0", 1);
		return;
	}
	while (number) {
		digits[count++] = (char)('0' + number % 10);
		number /= 10;
	}
	while (count--)
		(void)ironos_write(&digits[count], 1);
}

static int write_all(int handle, const char *buf, size_t size)
{
	size_t done = 0;

	while (done < size) {
		long n = ironos_file_write(handle, buf + done, size - done);

		if (n <= 0)
			return -1;
		done += (size_t)n;
	}
	return 0;
}

static __attribute__((noreturn)) void fail(const char *where, long ret)
{
	put_text("crash: FAIL ");
	put_text(where);
	put_text(" ");
	put_number(ret);
	put_text("\n");
	ironos_exit_code(1);
}

__attribute__((noreturn)) void _start(struct ironos_start *start)
{
	unsigned long round = 0;
	size_t i;
	long handle;
	long ret;

	(void)start;
	for (i = 0; i < WORK_SIZE; i++)
		work_buf[i] = (char)('A' + (i % 26));
	for (i = 0; i < FAT_SIZE; i++)
		fat_buf[i] = (char)('a' + (i % 26));

	put_text("crash: writing\n");
	handle = ironos_file_open(FAT_FILE,
				  IRONOS_OPEN_WRITE | IRONOS_OPEN_CREATE);
	if (handle < 0)
		fail("open fat", handle);
	if (write_all(handle, fat_buf, FAT_SIZE) < 0)
		fail("write fat", -1);
	ret = ironos_file_close(handle);
	if (ret < 0)
		fail("close fat", ret);

	put_text("crash: ext2\n");
	for (;;) {
		work_buf[0] = (char)('0' + (round % 10));
		handle = ironos_file_open(WORK_FILE,
					  IRONOS_OPEN_READ | IRONOS_OPEN_WRITE |
					  IRONOS_OPEN_CREATE | IRONOS_OPEN_TRUNC);
		if (handle < 0)
			fail("open work", handle);
		if (write_all(handle, work_buf, WORK_SIZE) < 0)
			fail("write work", -1);
		ret = ironos_file_close(handle);
		if (ret < 0)
			fail("close work", ret);
		round++;
	}
}