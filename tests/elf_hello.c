/* SPDX-License-Identifier: GPL-2.0 */
#include <ironos/start.h>
#include <ironos/syscall.h>

extern const char *ironos_message(void);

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

static void put_number(unsigned long value)
{
	char digits[24];
	int count = 0;

	if (!value) {
		(void)ironos_write("0", 1);
		return;
	}
	while (value) {
		digits[count++] = (char)('0' + value % 10);
		value /= 10;
	}
	while (count--)
		(void)ironos_write(&digits[count], 1);
}

static int start_valid(const struct ironos_start *start)
{
	static const char magic[8] = {
		'I', 'R', 'O', 'N', 'S', 'T', 'A', 'R',
	};
	unsigned int i;

	if (!start || start->version != IRONOS_START_VERSION ||
	    start->size != sizeof(*start))
		return 0;
	for (i = 0; i < sizeof(magic); i++) {
		if (start->magic[i] != magic[i])
			return 0;
	}
	return 1;
}

__attribute__((noreturn)) void _start(struct ironos_start *start)
{
	const char *message = ironos_message();
	struct ironos_time now;
	char *heap;
	long handle;
	char buffer[32];

	put_text(message);
	if (!start_valid(start)) {
		put_text("start: bad block\n");
		ironos_exit();
	}

	put_text("start: execfn=");
	put_text(start->execfn);
	put_text(" uid=");
	put_number(start->uid);
	put_text(" gid=");
	put_number(start->gid);
	put_text(" pid=");
	put_number((unsigned long)ironos_getpid());
	put_text(" args=");
	put_number(start->argc);
	put_text("\n");
	for (unsigned int i = 0; i < start->argc; i++) {
		put_text("argv[");
		put_number(i);
		put_text("]=");
		put_text(start->argv[i]);
		put_text("\n");
	}

	if (ironos_time(&now) == 0) {
		put_text("time: ");
		put_number(now.year);
		put_text("-");
		put_number(now.month);
		put_text("-");
		put_number(now.day);
		put_text(" ");
		put_number(now.hour);
		put_text(":");
		put_number(now.minute);
		put_text(":");
		put_number(now.second);
		put_text("\n");
	} else {
		put_text("time: failed\n");
	}
	put_text("uptime: ");
	put_number(ironos_uptime());
	put_text(" ms\n");

	heap = ironos_mem_alloc(4096);
	if (heap)
		put_text("heap: ok\n");
	else
		put_text("heap: failed\n");

	handle = ironos_file_open("/iron/work/demo.txt",
				  IRONOS_OPEN_READ | IRONOS_OPEN_WRITE |
				  IRONOS_OPEN_CREATE | IRONOS_OPEN_TRUNC);
	if (handle < 0) {
		put_text("file: open failed\n");
		ironos_exit();
	}
	put_text("file write: ");
	put_number((unsigned long)ironos_file_write(handle, "iron-file-ok\n", 13));
	put_text("\n");
	(void)ironos_file_close(handle);

	handle = ironos_file_open("/iron/work/demo.txt", IRONOS_OPEN_READ);
	if (handle < 0) {
		put_text("file: reopen failed\n");
		ironos_exit();
	}
	long count = ironos_file_read(handle, buffer, sizeof(buffer));

	put_text("file read: ");
	if (count > 0)
		(void)ironos_write(buffer, (size_t)count);
	else
		put_text("failed");
	put_text("\n");
	(void)ironos_file_close(handle);
	ironos_exit();
}