/* SPDX-License-Identifier: GPL-2.0 */
#include <ironos/native.h>
#include <ironos/io/io.h>
#include "io_internal.h"

struct io_sysinfo io_si_cache;
static u64 io_si_stamp;
static int io_si_valid;

void io_sysinfo_refresh(void)
{
	u64 now = ironos_uptime();

	if (io_si_valid && now - io_si_stamp < 200)
		return;
	memset(&io_si_cache, 0, sizeof(io_si_cache));
	if (ironos_sysinfo((struct ironos_sysinfo *)&io_si_cache) < 0) {
		memset(&io_si_cache, 0, sizeof(io_si_cache));
		io_si_stamp = now;
		io_si_valid = 1;
		return;
	}
	io_si_stamp = now;
	io_si_valid = 1;
}

void io_sysinfo_expire(void)
{
	io_si_valid = 0;
}

u64 io_memory_total(void)
{
	io_sysinfo_refresh();
	return io_si_cache.total_mem;
}

u64 io_memory_free(void)
{
	io_sysinfo_refresh();
	return io_si_cache.free_mem;
}

u64 io_pages_total(void)
{
	io_sysinfo_refresh();
	return io_si_cache.total_pages;
}

u64 io_pages_free_count(void)
{
	io_sysinfo_refresh();
	return io_si_cache.free_pages;
}

int io_vmm_selftest(void)
{
	return 0;
}

unsigned long io_critical_enter(void)
{
	return 0;
}

void io_critical_leave(unsigned long flags)
{
	(void)flags;
}

void io_slab_print_stats(void)
{
	char buf[256];

	if (ironos_sysinfo_text(IO_SYSINFO_TXT_SLAB, buf,
				sizeof(buf)) < 0)
		io_print("slab: unavailable\n");
}

int xhci_keyboard_ready(void)
{
	io_sysinfo_refresh();
	return !!(io_si_cache.flags & IO_SYSINFO_F_USB_KBD);
}

int xhci_mouse_ready(void)
{
	io_sysinfo_refresh();
	return !!(io_si_cache.flags & IO_SYSINFO_F_USB_MOUSE);
}

void xhci_poll(void)
{
}

int keyboard_getc(void)
{
	return -1;
}

int uart_rx_ready(void)
{
	return 0;
}

int uart_getc(void)
{
	return -1;
}

int block_ready(void)
{
	io_sysinfo_refresh();
	return io_si_cache.block_sectors != 0;
}

u64 block_sectors(void)
{
	io_sysinfo_refresh();
	return io_si_cache.block_sectors;
}

int block_flush(void)
{
	return 0;
}

int fat32_ready(void)
{
	struct io_node *disk;

	io_sysinfo_refresh();
	if (!(io_si_cache.flags & IO_SYSINFO_F_FAT32))
		return 0;
	disk = io_fs_lookup("/disk", io_fs_root());
	return disk && IO_IS_DIR(disk->mode);
}

static struct io_fat32_info fat_info;

const struct io_fat32_info *fat32_get_info(void)
{
	memset(&fat_info, 0, sizeof(fat_info));
	fat_info.bytes_per_sector = 512;
	return &fat_info;
}

int fat32_read(const char *path, void *buf, u32 max)
{
	struct io_stat st;
	long h;
	long n;

	if (!path || !buf)
		return -EINVAL;
	h = ironos_file_open(path, IO_OPEN_READ);
	if (h < 0)
		return (int)h;
	n = ironos_file_read(h, buf, max);
	(void)ironos_file_close(h);
	if (n < 0)
		return (int)n;
	(void)st;
	return (int)n;
}

int fat32_write(const char *path, const void *buf, u32 len)
{
	long h;
	long n;

	if (!path || !buf)
		return -EINVAL;
	h = ironos_file_open(path, IO_OPEN_WRITE | IO_OPEN_CREATE |
			     IO_OPEN_TRUNC);
	if (h < 0)
		return (int)h;
	n = ironos_file_write(h, buf, len);
	(void)ironos_file_close(h);
	if (n < 0)
		return (int)n;
	return (int)n;
}

int fat32_list(const char *path,
	       int (*cb)(const char *name, u64 size, u8 attr, void *arg),
	       void *arg)
{
	struct io_node *dir;
	char name[IO_NAME_MAX + 1];
	unsigned long i = 0;

	dir = io_fs_lookup(path, io_fs_root());
	if (!dir)
		return -ENOENT;
	while (ironos_readdir(dir->path, i++, name, sizeof(name)) > 0) {
		struct io_node *child = io_fs_child(dir, name);
		u8 attr = child && IO_IS_DIR(child->mode) ? 0x10 : 0;

		if (cb && cb(name, child ? child->size : 0, attr, arg))
			break;
	}
	return 0;
}

int ntfs_mount_count(void)
{
	io_sysinfo_refresh();
	return (int)io_si_cache.ntfs_count;
}

const struct io_ntfs_mount_info *ntfs_mount_get(int index)
{
	static struct io_ntfs_mount_info mounts[NTFS_MAX_MOUNTS];
	static int built;

	if (!built) {
		int n = ntfs_mount_count();
		int i;

		if (n > NTFS_MAX_MOUNTS)
			n = NTFS_MAX_MOUNTS;
		for (i = 0; i < n; i++) {
			snprintf(mounts[i].name, sizeof(mounts[i].name),
				 "%c", 'c' + i);
		}
		built = 1;
	}
	if (index < 0 || index >= NTFS_MAX_MOUNTS || !mounts[index].name[0])
		return NULL;
	return &mounts[index];
}

int ext2_wal_ready(void)
{
	io_sysinfo_refresh();
	return !!(io_si_cache.flags & IO_SYSINFO_F_WAL);
}

u32 ext2_wal_generation(void)
{
	return 0;
}

u32 ext2_wal_recovered(void)
{
	return 0;
}

void io_boot_time_print(void)
{
	u64 ms = ironos_uptime();

	io_print("boottime: shell=%llu ms desktop started in userspace\n",
	       (unsigned long long)ms);
}

/* ---- timer / rtc ---- */
u64 io_jiffies(void)
{
	return ironos_uptime();
}

unsigned int io_uptime_seconds(void)
{
	return (unsigned int)(ironos_uptime() / 1000);
}

int io_rtc_read(struct io_rtc *t)
{
	struct ironos_time tm;

	if (!t)
		return -EINVAL;
	if (ironos_time(&tm) < 0)
		return -1;
	t->year = (u16)tm.year;
	t->month = tm.month;
	t->day = tm.day;
	t->hour = tm.hour;
	t->min = tm.minute;
	t->sec = tm.second;
	return 0;
}

int io_time_set_unix(long unix_seconds)
{
	return ironos_set_time(unix_seconds) < 0 ? -1 : 0;
}

long io_time_unix(void)
{
	struct io_rtc t;
	long y, era, yoe, doy, doe;

	if (io_rtc_read(&t) < 0 || t.year < 1970 || t.month < 1 ||
	    t.month > 12 || t.day < 1 || t.day > 31)
		return -1;
	y = (long)t.year - (t.month <= 2);
	era = (y >= 0 ? y : y - 399) / 400;
	yoe = y - era * 400;
	doy = (153 * (t.month + (t.month > 2 ? -3 : 9)) + 2) / 5 +
	      t.day - 1;
	doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
	return (era * 146097 + doe - 719468) * 86400L +
	       (long)t.hour * 3600L + (long)t.min * 60L + t.sec;
}

int io_rtc_format(char *buf, size_t len)
{
	struct io_rtc t;

	if (!buf || io_rtc_read(&t) < 0)
		return -1;
	snprintf(buf, len, "%04u-%02u-%02u %02u:%02u:%02u",
		 (unsigned int)t.year, t.month, t.day, t.hour, t.min, t.sec);
	return 0;
}

/* ---- HDA ---- */
int hda_ready(void)
{
	io_sysinfo_refresh();
	return !!(io_si_cache.flags & IO_SYSINFO_F_HDA);
}

int hda_beep(u32 ms)
{
	return (int)ironos_hda_cmd(IO_HDA_BEEP, ms);
}

int hda_play_file(const char *path)
{
	(void)path;
	return -ENOTSUP;
}

int hda_set_volume(int percent)
{
	return (int)ironos_hda_cmd(IO_HDA_SET_VOLUME, (unsigned int)percent);
}

int hda_volume(void)
{
	long v = ironos_hda_cmd(IO_HDA_VOLUME, 0);

	return v < 0 ? 0 : (int)v;
}

void hda_print(void)
{
	char buf[512];

	if (ironos_sysinfo_text(IO_SYSINFO_TXT_HDA, buf, sizeof(buf)) < 0)
		io_print("hda: unavailable\n");
}

long io_sysinfo_get(struct io_sysinfo *out)
{
	if (!out)
		return -EINVAL;
	return ironos_sysinfo((struct ironos_sysinfo *)out);
}

long io_sysinfo_text(unsigned int op, char *out, size_t size)
{
	return ironos_sysinfo_text(op, out, size);
}

long io_sysinfo_console_count(void)
{
	return ironos_sysinfo_console_count();
}

long io_sysinfo_console_line(unsigned int index, char *out, size_t size)
{
	return ironos_sysinfo_console_line(index, out, size);
}

long io_sysctl(unsigned int op, const char *in, char *out, size_t outlen)
{
	return ironos_sysctl(op, in, out, outlen);
}

long io_power(unsigned int action)
{
	return ironos_power(action);
}

long io_hda_cmd(unsigned int op, unsigned int arg)
{
	return ironos_hda_cmd(op, arg);
}

unsigned long io_uptime_ms(void)
{
	return ironos_uptime();
}

long io_time_get(struct io_file_time *out)
{
	struct ironos_time tm;
	long r;

	if (!out)
		return -EINVAL;
	r = ironos_time(&tm);
	if (r < 0)
		return r;
	out->year = tm.year;
	out->month = tm.month;
	out->day = tm.day;
	out->hour = tm.hour;
	out->minute = tm.minute;
	out->second = tm.second;
	return r;
}


long io_audit(char *buf, size_t cap, int clear)
{
	return ironos_audit(clear ? 1 : 0, buf, cap);
}
