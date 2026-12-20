/* SPDX-License-Identifier: GPL-2.0 */
#include <ironos/syscall.h>
#include <kernel/block.h>
#include <kernel/boottime.h>
#include <kernel/errno.h>
#include <kernel/ext2.h>
#include <kernel/fat32.h>
#include <kernel/gui.h>
#include <kernel/hda.h>
#include <kernel/mm.h>
#include <kernel/net.h>
#include <kernel/ntfs.h>
#include <kernel/persist.h>
#include <kernel/printk.h>
#include <kernel/proc.h>
#include <kernel/rtc.h>
#include <kernel/sched.h>
#include <kernel/shell.h>
#include <kernel/string.h>
#include <kernel/timer.h>
#include <kernel/types.h>
#include <kernel/usb.h>
#include <ironos/version.h>

#include "shell.h"

unsigned long irq_save_flags(void);
void irq_restore_flags(unsigned long flags);

static void print_sysinfo_text(unsigned int op)
{
	char buf[512];
	long n = ironos_sysinfo_text(op, buf, sizeof(buf) - 1);

	if (n > 0) {
		buf[(size_t)n < sizeof(buf) ? (size_t)n : sizeof(buf) - 1] = '\0';
		printk("%s", buf);
	}
}

void cmd_uname(void)
{
	print_sysinfo_text(IRONOS_SYSINFO_TXT_UNAME);
}

void cmd_free(void)
{
	struct ironos_sysinfo si;

	if (ironos_sysinfo(&si) < 0) {
		printk("free: unavailable\n");
		return;
	}
	printk("              total        used        free\n");
	printk("Mem:    %10llu %10llu %10llu\n",
	       (unsigned long long)(si.total_mem >> 10),
	       (unsigned long long)((si.total_mem - si.free_mem) >> 10),
	       (unsigned long long)(si.free_mem >> 10));
	printk("Pages:  %10llu %10llu %10llu\n",
	       (unsigned long long)si.total_pages,
	       (unsigned long long)(si.total_pages - si.free_pages),
	       (unsigned long long)si.free_pages);
}

void cmd_uptime(void)
{
	printk("up %llu seconds\n",
	       (unsigned long long)get_uptime_seconds());
}

void cmd_date(void)
{
	print_sysinfo_text(IRONOS_SYSINFO_TXT_DATE);
}

void cmd_vmm(void)
{
	print_sysinfo_text(IRONOS_SYSINFO_TXT_VMM);
}

void cmd_user(int argc, char **argv)
{
	u32 count = 1;
	u32 i;

	if (argc > 1 && shell_parse_uint(argv[1], &count) < 0) {
		printk("user: bad count %s\n", argv[1]);
		return;
	}
	if (count == 0)
		count = 1;
	if (count > 8)
		count = 8;

	for (i = 0; i < count; i++) {
		if (user_spawn() < 0) {
			printk("user: spawn failed\n");
			break;
		}
	}
}

void cmd_disk(void)
{
	print_sysinfo_text(IRONOS_SYSINFO_TXT_DISK);
}

void cmd_settings(int argc, char **argv)
{
	if (argc < 2) {
		printk("settings: %s\n", gui_settings_status());
		printk("usage: settings save|load|reset\n");
		return;
	}

	if (!strcmp(argv[1], "save"))
		printk("settings: %s\n", gui_settings_save() < 0 ?
		       "save failed" : "saved");
	else if (!strcmp(argv[1], "load"))
		printk("settings: %s\n", gui_settings_load() < 0 ?
		       "no valid record" : "loaded");
	else if (!strcmp(argv[1], "reset"))
		printk("settings: %s\n", gui_settings_reset() < 0 ?
		       "erase failed" : "defaults restored");
	else
		printk("settings: unknown action %s\n", argv[1]);
}

void cmd_persist(void)
{
	print_sysinfo_text(IRONOS_SYSINFO_TXT_PERSIST);
}

void cmd_log(void)
{
	char buf[2048];
	long n = ironos_sysinfo_text(IRONOS_SYSINFO_TXT_LOG, buf,
				     sizeof(buf) - 1);

	if (n <= 0) {
		printk("log: no persistent entries\n");
		return;
	}
	buf[(size_t)n < sizeof(buf) ? (size_t)n : sizeof(buf) - 1] = '\0';
	printk("%s", buf);
}

void cmd_pdata(int argc, char **argv)
{
	char text[512];
	char buf[1024];
	int n;

	if (argc > 1) {
		shell_join_args(argc, argv, 1, text, sizeof(text));
		if (persist_user_write(text) < 0)
			printk("pdata: write failed\n");
		else
			printk("pdata: stored %u bytes in %s\n",
			       (unsigned int)strlen(text), PERSIST_USER_PATH);
		return;
	}

	n = persist_user_read(buf, sizeof(buf) - 1);
	if (n < 0) {
		printk("pdata: no user data\n");
		return;
	}
	buf[n] = '\0';
	printk("%s\n", buf);
}

void cmd_boottime(void)
{
	boot_time_print();
}

void cmd_hw(void)
{
	print_sysinfo_text(IRONOS_SYSINFO_TXT_HW);
}

void cmd_bootinfo(void)
{
	print_sysinfo_text(IRONOS_SYSINFO_TXT_BOOTINFO);
}

void cmd_help(void)
{
	printk("built-in commands:\n");
	printk("  help            show this help\n");
	printk("  uname           print system information\n");
	printk("  pwd             print working directory\n");
	printk("  cd <dir>        change directory\n");
	printk("  ls [path]       list directory contents\n");
	printk("  cat <file>      print file contents\n");
	printk("  echo <text> [>|>> file]  print, overwrite, or append\n");
	printk("  mkdir <dir>     create directory\n");
	printk("  touch <file>    create empty file\n");
	printk("  rm <file>       remove file\n");
	printk("  install <file> [app|lib]  install a program (.apc) or library (root)\n");
	printk("  pkg create <name> <version> <manifest> <output>  build a MEXI package archive (root)\n");
	printk("  pkg install <archive>  install an MEXI package archive (root)\n");
	printk("  pkg fetch <http-url> <sha256>  fetch a pinned MEXI package archive (root)\n");
	printk("  pkg repo add <url> <public-key>  configure a signed repository (root)\n");
	printk("  pkg repo update  update packages from the signed repository (root)\n");
	printk("  pkg list        list installed packages\n");
	printk("  pkg info <name> show installed or repository package information\n");
	printk("  pkg search [text]  search the signed repository index\n");
	printk("  pkg upgrade     update installed packages from the repository (root)\n");
	printk("  pkg remove <name>  remove a package and its files (root)\n");
	printk("  pkg remove <app|lib> <name>  remove an installed file (root)\n");
	printk("  run <program> [args...]  launch an IronOS program (.apc ELF)\n");
	printk("  stat <path>     show inode information\n");
	printk("  chmod <mode> <path>  change permission bits\n");
	printk("  chown <uid[:gid]> <path>  change owner/group\n");
	printk("  id              show current credentials\n");
	printk("  umask [mode]    show or set creation mask\n");
	printk("  label <path> [type]  show or set MAC label\n");
	printk("  policy status|load <file>  manage MAC policy\n");
	printk("  login/logout   authenticate or end the current session\n");
	printk("  exit           end the current session\n");
	printk("  su [name]      switch account after password verification\n");
	printk("  sudo <command> run one command as root\n");
	printk("  useradd <name> create a local account (root only)\n");
	printk("  userdel <name> delete a local account; retain its home (root only)\n");
	printk("  passwd         change the current account password\n");
	printk("  free            show memory usage\n");
	printk("  uptime          show uptime\n");
	printk("  date            show RTC date and time\n");
	printk("  vmm             show paging state and run a map test\n");
	printk("  disk            show block device and fat32 volume\n");
	printk("  fatls           list the fat32 root directory\n");
	printk("  fatcat <file>   print a fat32 file\n");
	printk("  fatput <file> <text>  create or overwrite a fat32 file\n");
	printk("  fatfs           run fat32 mkdir/write/unlink self-test\n");
	printk("  ntfsw           overwrite a file under /c through NTFS write\n");
	printk("  settings [save|load|reset]  persistent desktop settings\n");
	printk("  persist         show FAT/WAL persistence state\n");
	printk("  log             dump the persistent boot log\n");
	printk("  pdata [text]    read or write persistent user data\n");
	printk("  bootinfo        show the last confirmed boot marker\n");
	printk("  boottime        show boot stage timings\n");
	printk("  hw              show memory, storage, USB, HDA and net readiness\n");
	printk("  user [n]        spawn n ring 3 demo processes (default 1)\n");
	printk("  ps              list scheduler tasks\n");
	printk("  hda             show HDA codec output path\n");
	printk("  beep [ms]       play a test tone through HDA\n");
	printk("  net             show network device and counters\n");
	printk("  route           show the IPv4 route table\n");
	printk("  dhcp configure|renew|release  manage the IPv4 lease\n");
	printk("  ping <ip> [n]   ICMP echo to an address\n");
	printk("  ping6 <addr> [n] ICMPv6 echo to a link-local address\n");
	printk("  udp <ip> <port> <text>  send a UDP datagram and wait for a reply\n");
	printk("  tcp <ip> <port> <text>  TCP request/response exchange\n");
	printk("  dns <name>      resolve a name through the built-in DNS\n");
	printk("  slab            show slab allocator stats\n");
	printk("  clear           clear the screen\n");
	printk("  reboot          reboot the machine\n");
	printk("  poweroff        power off the machine\n");
}

void cmd_kill(int argc, char **argv)
{
	u32 pid = 0;
	u32 sig = 15;
	int ret;
	int i = 1;

	if (argc < 2) {
		printk("usage: kill [-9] <pid>\n");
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
		printk("kill: invalid pid\n");
		return;
	}
	ret = task_signal(pid, sig);
	if (ret < 0)
		printk("kill: %s (%d)\n", strerror(ret), ret);
}

void cmd_sleep(int argc, char **argv)
{
	u32 seconds;

	if (argc < 2 || !shell_parse_uint(argv[1], &seconds) ||
	    seconds > 3600) {
		printk("usage: sleep <seconds>\n");
		return;
	}
	task_sleep_ms(seconds * 1000);
}

void cmd_guiperf(int argc, char **argv)
{
	struct gui_perf_stats st;

	(void)argc;
	(void)argv;
	gui_perf_read(&st);
	printk("gui perf: full=%llu region=%llu cursor=%llu\n",
	       (unsigned long long)st.full_frames,
	       (unsigned long long)st.region_frames,
	       (unsigned long long)st.cursor_frames);
	printk("gui perf: last full=%llu us region=%llu us avg full=%llu us region=%llu us\n",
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
	struct ironos_proc_info list[32];
	long count;
	long i;

	count = ironos_procs(list, 32);
	if (count < 0) {
		printk("ps: unavailable\n");
		return;
	}
	printk("  PID  STATE    NAME\n");
	for (i = 0; i < count; i++) {
		u32 st = list[i].state;

		if (st > 3)
			st = 3;
		printk("  %u  %s  %s\n", (unsigned int)list[i].pid,
		       states[st], list[i].name);
	}
}

void cmd_lock(void)
{
	int ret;

	if (!shell_current_login()[0]) {
		printk("lock: no active account\n");
		return;
	}
	ret = gui_lock_screen();
	if (ret < 0)
		printk("lock: desktop is unavailable\n");
	else
		printk("desktop locked\n");
}

void cmd_hda(void)
{
	hda_print();
}

void cmd_beep(int argc, char **argv)
{
	u32 ms = 300;

	if (argc > 1 && shell_parse_uint(argv[1], &ms) < 0) {
		printk("beep: bad duration %s\n", argv[1]);
		return;
	}
	if (ms > 5000)
		ms = 5000;

	if (!hda_ready()) {
		printk("beep: no HDA codec ready\n");
		return;
	}

	printk("beep: %u ms\n", ms);
	if (hda_beep(ms) < 0)
		printk("beep: playback failed\n");
	else
		printk("beep: done\n");
}

void cmd_poweroff(void)
{
	printk("powering off...\n");
	(void)ironos_power(IRONOS_POWER_OFF);
	for (;;)
		ironos_sleep(1000);
}

void cmd_reboot(void)
{
	printk("rebooting...\n");
	(void)ironos_power(IRONOS_POWER_REBOOT);
	for (;;)
		ironos_sleep(1000);
}
