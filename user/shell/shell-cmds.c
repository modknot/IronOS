/* SPDX-License-Identifier: GPL-2.0 */
#include <ironos/io/io.h>
#include <ironos/io/storage.h>
#include <ironos/io/time.h>
#include <ironos/io/errno.h>
#include <ironos/io/storage.h>
#include <ironos/io/storage.h>
#include <ironos/io/gui.h>
#include <ironos/io/audio.h>
#include <ironos/io/memory.h>
#include <ironos/io/net.h>
#include <ironos/io/storage.h>
#include <ironos/io/persist.h>
#include <ironos/io/print.h>
#include <ironos/io/process.h>
#include <ironos/io/time.h>
#include <ironos/io/process.h>
#include <ironos/io/shell.h>
#include <ironos/io/string.h>
#include <ironos/io/time.h>
#include <ironos/io/types.h>
#include <ironos/io/usb.h>
#include <ironos/version.h>

#include "shell.h"

unsigned long io_critical_enter(void);
void io_critical_leave(unsigned long flags);

static void print_sysinfo_text(unsigned int op)
{
	char buf[512];
	long n = io_sysinfo_text(op, buf, sizeof(buf) - 1);

	if (n > 0) {
		buf[(size_t)n < sizeof(buf) ? (size_t)n : sizeof(buf) - 1] = '\0';
		io_print("%s", buf);
	}
}

void cmd_uname(void)
{
	print_sysinfo_text(IO_SYSINFO_TXT_UNAME);
}

void cmd_free(void)
{
	struct io_sysinfo si;

	if (io_sysinfo_get(&si) < 0) {
		io_print("free: unavailable\n");
		return;
	}
	io_print("              total        used        free\n");
	io_print("Mem:    %10llu %10llu %10llu\n",
	       (unsigned long long)(si.total_mem >> 10),
	       (unsigned long long)((si.total_mem - si.free_mem) >> 10),
	       (unsigned long long)(si.free_mem >> 10));
	io_print("Pages:  %10llu %10llu %10llu\n",
	       (unsigned long long)si.total_pages,
	       (unsigned long long)(si.total_pages - si.free_pages),
	       (unsigned long long)si.free_pages);
}

void cmd_uptime(void)
{
	io_print("up %llu seconds\n",
	       (unsigned long long)io_uptime_seconds());
}

void cmd_date(void)
{
	print_sysinfo_text(IO_SYSINFO_TXT_DATE);
}

void cmd_vmm(void)
{
	print_sysinfo_text(IO_SYSINFO_TXT_VMM);
}

void cmd_user(int argc, char **argv)
{
	u32 count = 1;
	u32 i;

	if (argc > 1 && shell_parse_uint(argv[1], &count) < 0) {
		io_print("user: bad count %s\n", argv[1]);
		return;
	}
	if (count == 0)
		count = 1;
	if (count > 8)
		count = 8;

	for (i = 0; i < count; i++) {
		if (io_spawn_default() < 0) {
			io_print("user: spawn failed\n");
			break;
		}
	}
}

void cmd_disk(void)
{
	print_sysinfo_text(IO_SYSINFO_TXT_DISK);
}

void cmd_settings(int argc, char **argv)
{
	if (argc < 2) {
		io_print("settings: %s\n", gui_settings_status());
		io_print("usage: settings save|load|reset\n");
		return;
	}

	if (!strcmp(argv[1], "save"))
		io_print("settings: %s\n", gui_settings_save() < 0 ?
		       "save failed" : "saved");
	else if (!strcmp(argv[1], "load"))
		io_print("settings: %s\n", gui_settings_load() < 0 ?
		       "no valid record" : "loaded");
	else if (!strcmp(argv[1], "reset"))
		io_print("settings: %s\n", gui_settings_reset() < 0 ?
		       "erase failed" : "defaults restored");
	else
		io_print("settings: unknown action %s\n", argv[1]);
}

void cmd_persist(void)
{
	print_sysinfo_text(IO_SYSINFO_TXT_PERSIST);
}

void cmd_log(void)
{
	char buf[2048];
	long n = io_sysinfo_text(IO_SYSINFO_TXT_LOG, buf,
				     sizeof(buf) - 1);

	if (n <= 0) {
		io_print("log: no persistent entries\n");
		return;
	}
	buf[(size_t)n < sizeof(buf) ? (size_t)n : sizeof(buf) - 1] = '\0';
	io_print("%s", buf);
}

void cmd_crash(int argc, char **argv)
{
	char buf[1024];
	long n;

	if (argc > 1 && !strcmp(argv[1], "clear")) {
		char ok[64];

		n = io_sysinfo_text(IO_SYSINFO_TXT_CRASH_CLEAR, ok,
				    sizeof(ok));
		if (n > 0)
			io_print("%s", ok);
		return;
	}
	(void)argv;
	n = io_sysinfo_text(IO_SYSINFO_TXT_CRASH, buf, sizeof(buf) - 1);
	if (n <= 0) {
		io_print("crash: no crash dump\n");
		return;
	}
	buf[(size_t)n < sizeof(buf) ? (size_t)n : sizeof(buf) - 1] = '\0';
	io_print("%s\n", buf);
}

void cmd_pdata(int argc, char **argv)
{
	char text[512];
	char buf[1024];
	int n;

	if (argc > 1) {
		shell_join_args(argc, argv, 1, text, sizeof(text));
		if (persist_user_write(text) < 0)
			io_print("pdata: write failed\n");
		else
			io_print("pdata: stored %u bytes in %s\n",
			       (unsigned int)strlen(text), PERSIST_USER_PATH);
		return;
	}

	n = persist_user_read(buf, sizeof(buf) - 1);
	if (n < 0) {
		io_print("pdata: no user data\n");
		return;
	}
	buf[n] = '\0';
	io_print("%s\n", buf);
}

void cmd_boottime(void)
{
	io_boot_time_print();
}

void cmd_hw(void)
{
	print_sysinfo_text(IO_SYSINFO_TXT_HW);
}

void cmd_bootinfo(void)
{
	print_sysinfo_text(IO_SYSINFO_TXT_BOOTINFO);
}

void cmd_help(void)
{
	io_print("built-in commands:\n");
	io_print("  help            show this help\n");
	io_print("  uname           print system information\n");
	io_print("  pwd             print working directory\n");
	io_print("  cd <dir>        change directory\n");
	io_print("  ls [path]       list directory contents\n");
	io_print("  cat <file>      print file contents\n");
	io_print("  echo <text> [>|>> file]  print, overwrite, or append\n");
	io_print("  mkdir <dir>     create directory\n");
	io_print("  touch <file>    create empty file\n");
	io_print("  rm <file>       remove file\n");
	io_print("  install <file> [app|lib]  install a program (.apc) or library (overlord)\n");
	io_print("  pkg create <name> <version> <manifest> <output>  build a MEXI package archive (overlord)\n");
	io_print("  pkg install <archive>  install an MEXI package archive (overlord)\n");
	io_print("  pkg fetch <http-url> <sha256>  fetch a pinned MEXI package archive (overlord)\n");
	io_print("  pkg repo add <url> <public-key>  configure a signed repository (overlord)\n");
	io_print("  pkg repo update  update packages from the signed repository (overlord)\n");
	io_print("  pkg list        list installed packages\n");
	io_print("  pkg info <name> show installed or repository package information\n");
	io_print("  pkg search [text]  search the signed repository index\n");
	io_print("  pkg upgrade     update installed packages from the repository (overlord)\n");
	io_print("  pkg remove <name>  remove a package and its files (overlord)\n");
	io_print("  pkg remove <app|lib> <name>  remove an installed file (overlord)\n");
	io_print("  run <program> [args...]  launch an IronOS program (.apc ELF)\n");
	io_print("  stat <path>     show inode information\n");
	io_print("  chmod <mode> <path>  change permission bits\n");
	io_print("  chown <uid[:gid]> <path>  change owner/group (overlord)\n");
	io_print("  id              show current credentials\n");
	io_print("  umask [mode]    show or set creation mask\n");
	io_print("  label <path> [type]  show or set MAC label (set: overlord)\n");
	io_print("  policy status|load <file>  manage MAC policy (load: overlord)\n");
	io_print("  login/logout   authenticate or end the current session\n");
	io_print("  exit           end the current session\n");
	io_print("  su [name]      switch account after password verification\n");
	io_print("  sudo <command> run one command as overlord\n");
	io_print("  useradd <name> create a local account (overlord only)\n");
	io_print("  userdel <name> delete a local account; retain its home (overlord only)\n");
	io_print("  passwd         change the current account password\n");
	io_print("  free            show memory usage\n");
	io_print("  uptime          show uptime\n");
	io_print("  date            show RTC date and time\n");
	io_print("  vmm             show paging state and run a map test\n");
	io_print("  disk            show block device and fat32 volume\n");
	io_print("  fatls           list the fat32 root directory (overlord)\n");
	io_print("  fatcat <file>   print a fat32 file (overlord)\n");
	io_print("  fatput <file> <text>  create or overwrite a fat32 file (overlord)\n");
	io_print("  fatfs           run fat32 mkdir/write/unlink self-test (overlord)\n");
	io_print("  ntfsw           overwrite a file under /c through NTFS write (overlord)\n");
	io_print("  settings [save|load|reset]  persistent desktop settings (actions: overlord)\n");
	io_print("  persist         show FAT/WAL persistence state\n");
	io_print("  log             dump the persistent boot log\n");
	io_print("  pdata [text]    read or write persistent user data (write: overlord)\n");
	io_print("  bootinfo        show the last confirmed boot marker\n");
	io_print("  boottime        show boot stage timings\n");
	io_print("  hw              show memory, storage, USB, HDA and net readiness\n");
	io_print("  user [n]        spawn n ring 3 demo processes (default 1, overlord)\n");
	io_print("  ps              list scheduler tasks\n");
	io_print("  hda             show HDA codec output path\n");
	io_print("  beep [ms]       play a test tone through HDA (overlord)\n");
	io_print("  volume [0-100]  show or set HDA volume (set: overlord)\n");
	io_print("  net             show network device and counters\n");
	io_print("  route           show the IPv4 route table\n");
	io_print("  dhcp configure|renew|release  manage the IPv4 lease (overlord)\n");
	io_print("  ping <ip> [n]   ICMP echo to an address\n");
	io_print("  ping6 <addr> [n] ICMPv6 echo to a link-local address\n");
	io_print("  udp <ip> <port> <text>  send a UDP datagram and wait for a reply\n");
	io_print("  tcp <ip> <port> <text>  TCP request/response exchange\n");
	io_print("  dns <name>      resolve an IPv4 name through the built-in DNS\n"
	       "  dns6 <name>     resolve an IPv6 AAAA name\n"
	       "  fw list|conn|clear|del <n>|log on|off  show or manage the stateful firewall\n"
	       "  fw policy [in|out allow|deny]  set default policy\n"
	       "  fw add <allow|deny> [in|out|any] <proto> <src> <sport> <dst> <dport>\n"
	       "         [state any|new|established|invalid] [flags syn,!ack] [icmp-type n] [log]\n");
	io_print("  slab            show slab allocator stats\n");
	io_print("  clear           clear the screen\n");
	io_print("  sync            flush pending filesystem writes\n"
	       "  df              show filesystem space usage\n"
	       "  clip [set|clear|get]  system clipboard\n"
	       "  audit [clear]   show or clear kernel audit events\n"
	       "  reboot          reboot the machine\n");
	io_print("  poweroff        power off the machine\n");
	io_print("  Privileged commands require overlord: use 'sudo <command>' or 'su' and enter the overlord password.\n");
}

void cmd_kill(int argc, char **argv)
{
	u32 pid = 0;
	u32 sig = 15;
	int ret;
	int i = 1;

	if (argc < 2) {
		io_print("usage: kill [-9] <pid>\n");
		return;
	}
	if (!strcmp(argv[1], "-9")) {
		sig = 9;
		i = 2;
	} else if (!strcmp(argv[1], "-2") || !strcmp(argv[1], "-INT")) {
		sig = 2;
		i = 2;
	} else if (!strcmp(argv[1], "-15") || !strcmp(argv[1], "-TERM")) {
		sig = 15;
		i = 2;
	}
	if (i >= argc || !shell_parse_uint(argv[i], &pid)) {
		io_print("kill: invalid pid\n");
		return;
	}
	ret = io_kill(pid, sig);
	if (ret < 0)
		io_print("kill: %s (%d)\n", strerror(ret), ret);
}

void cmd_sleep(int argc, char **argv)
{
	u32 seconds;

	if (argc < 2 || !shell_parse_uint(argv[1], &seconds) ||
	    seconds > 3600) {
		io_print("usage: sleep <seconds>\n");
		return;
	}
	io_sleep(seconds * 1000);
}

void cmd_guiperf(int argc, char **argv)
{
	struct gui_perf_stats st;

	(void)argc;
	(void)argv;
	gui_perf_read(&st);
	io_print("gui perf: full=%llu region=%llu cursor=%llu\n",
	       (unsigned long long)st.full_frames,
	       (unsigned long long)st.region_frames,
	       (unsigned long long)st.cursor_frames);
	io_print("gui perf: last full=%llu us region=%llu us avg full=%llu us region=%llu us\n",
	       (unsigned long long)st.last_full_us,
	       (unsigned long long)st.last_region_us,
	       (unsigned long long)(st.full_frames ?
			st.full_us_total / st.full_frames : 0),
	       (unsigned long long)(st.region_frames ?
			st.region_us_total / st.region_frames : 0));
}

void cmd_sleep(int argc, char **argv);
void cmd_kill(int argc, char **argv);
void cmd_guiperf(int argc, char **argv);

void cmd_ps(void)
{
	static const char *const states[] = { "running", "ready", "sleep", "dead" };
	struct io_proc_info list[128];
	long count;
	long i;

	count = io_process_list(list, 128);
	if (count < 0) {
		io_print("ps: unavailable\n");
		return;
	}
	io_print("  PID  STATE    CPU(ms)  RSS(KiB)  NAME\n");
	for (i = 0; i < count; i++) {
		u32 st = list[i].state;

		if (st > 3)
			st = 3;
		io_print("  %u  %s  %llu  %llu  %s\n",
		       (unsigned int)list[i].pid, states[st],
		       (unsigned long long)list[i].cpu_ticks,
		       (unsigned long long)list[i].rss_pages * 4UL,
		       list[i].name);
	}
}

void cmd_lock(void)
{
	int ret;

	if (!shell_current_login()[0]) {
		io_print("lock: no active account\n");
		return;
	}
	ret = gui_lock_screen();
	if (ret < 0)
		io_print("lock: desktop is unavailable\n");
	else
		io_print("desktop locked\n");
}

void cmd_hda(void)
{
	hda_print();
}

void cmd_beep(int argc, char **argv)
{
	u32 ms = 300;

	if (argc > 1 && shell_parse_uint(argv[1], &ms) < 0) {
		io_print("beep: bad duration %s\n", argv[1]);
		return;
	}
	if (ms > 5000)
		ms = 5000;

	if (!hda_ready()) {
		io_print("beep: no HDA codec ready\n");
		return;
	}

	io_print("beep: %u ms\n", ms);
	if (hda_beep(ms) < 0)
		io_print("beep: playback failed\n");
	else
		io_print("beep: done\n");
}

void cmd_poweroff(void)
{
	io_print("powering off...\n");
	(void)io_power(IO_POWER_OFF);
	for (;;)
		io_sleep(1000);
}

void cmd_suspend(void)
{
	io_print("suspending to S3...\n");
	(void)io_power(IO_POWER_SLEEP);
	for (;;)
		io_sleep(1000);
}

void cmd_reboot(void)
{
	io_print("rebooting...\n");
	(void)io_power(IO_POWER_REBOOT);
	for (;;)
		io_sleep(1000);
}

void cmd_sync(void)
{
	int ret = io_sync();

	if (ret < 0)
		io_print("sync: failed (%d)\n", ret);
	else
		io_print("sync: all pending writes flushed\n");
}

static void df_one(const char *label, const char *path)
{
	struct io_statfs st;
	u64 total;
	u64 free_bytes;
	u64 used;
	int ret = io_fs_statfs(path, &st);

	if (ret < 0) {
		io_print("%-8s %-6s unavailable (%d)\n", label, path, ret);
		return;
	}
	total = st.total_blocks * st.block_size;
	free_bytes = st.free_blocks * st.block_size;
	used = total > free_bytes ? total - free_bytes : 0;
	io_print("%-8s %-6s %llu KiB total, %llu KiB used, %llu KiB free, block %llu\n",
		 label, path,
		 (unsigned long long)(total / 1024),
		 (unsigned long long)(used / 1024),
		 (unsigned long long)(free_bytes / 1024),
		 (unsigned long long)st.block_size);
}

void cmd_df(void)
{
	int i;

	df_one("ironfs", "/iron");
	df_one("fat32", "/disk");
	df_one("usbfat", "/usb");
	for (i = 0; i < ntfs_mount_count(); i++) {
		const struct io_ntfs_mount_info *m = ntfs_mount_get(i);
		char path[8] = "/";

		if (!m)
			continue;
		strncpy(path + 1, m->name, sizeof(path) - 2);
		path[sizeof(path) - 1] = '\0';
		df_one("ntfs", path);
	}
}

void cmd_clip(int argc, char **argv)
{
	static char buf[4096];
	long n;

	if (argc >= 2 && !strcmp(argv[1], "clear")) {
		io_clipboard_clear();
		io_print("clipboard cleared\n");
		return;
	}
	if (argc >= 2 && !strcmp(argv[1], "set")) {
		size_t used = 0;
		int i;

		for (i = 2; i < argc; i++) {
			size_t len = strlen(argv[i]);

			if (i > 2 && used + 1 < sizeof(buf))
				buf[used++] = ' ';
			if (used + len >= sizeof(buf))
				len = sizeof(buf) - 1 - used;
			memcpy(buf + used, argv[i], len);
			used += len;
		}
		buf[used] = '\0';
		n = io_clipboard_set(buf);
		if (n < 0)
			io_print("clip: set failed (%d)\n", (int)n);
		else
			io_print("clipboard: %lu bytes\n", (unsigned long)n);
		return;
	}
	n = io_clipboard_get(buf, sizeof(buf) - 1);
	if (n < 0) {
		io_print("clip: get failed (%d)\n", (int)n);
		return;
	}
	buf[n] = '\0';
	io_print("%s\n", buf);
}

void cmd_audit(int argc, char **argv)
{
	char buf[4096];
	int clear = argc >= 2 && !strcmp(argv[1], "clear");
	long n = io_audit(buf, sizeof(buf) - 1, clear);

	if (n < 0) {
		io_print("audit: failed (%ld)\n", n);
		return;
	}
	if (n <= 0) {
		io_print("audit: no events\n");
		return;
	}
	buf[n] = '\0';
	io_print("%s", buf);
}
