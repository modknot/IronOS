/* SPDX-License-Identifier: GPL-2.0 */

#include <asm/io.h>
#include <kernel/console.h>
#include <kernel/fs.h>
#include <kernel/keyboard.h>
#include <kernel/mm.h>
#include <kernel/printk.h>
#include <kernel/rtc.h>
#include <kernel/shell.h>
#include <kernel/string.h>
#include <kernel/timer.h>
#include <kernel/types.h>
#include <kernel/uart.h>
#include <kernel/usb.h>

#include "shell.h"

struct inode *shell_cwd;

void path_of(struct inode *inode, char *buf, size_t size)
{
	char parent[PATH_MAX];
	struct dentry *entry;
	const char *name = NULL;

	if (inode == ramfs_root() || !inode->parent) {
		strcpy(buf, "/");
		return;
	}

	path_of(inode->parent, parent, sizeof(parent));

	for (entry = inode->parent->children; entry; entry = entry->next) {
		if (entry->inode == inode) {
			name = entry->name;
			break;
		}
	}

	if (!name)
		name = "?";

	if (!strcmp(parent, "/"))
		snprintf(buf, size, "/%s", name);
	else
		snprintf(buf, size, "%s/%s", parent, name);
}

static int shell_readline(char *buf, size_t size)
{
	size_t len = 0;
	int c;

	for (;;) {
		c = -1;

		if (uart_rx_ready())
			c = uart_getc();
		else {
			xhci_poll();
			c = keyboard_getc();
		}

		if (c < 0) {
			hlt();
			continue;
		}

		if (c == '\r' || c == '\n') {
			buf[len] = '\0';
			printk("\n");
			return (int)len;
		}

		if (c == '\b' || c == 127) {
			if (len) {
				len--;
				buf[len] = '\0';
				printk("\b \b");
			}
			continue;
		}

		if (c >= 32 && c < 127 && len + 1 < size) {
			buf[len++] = (char)c;
			printk("%c", (char)c);
		}
	}
}

static int shell_tokenize(char *line, char **argv, int max)
{
	int argc = 0;
	char *p = line;

	while (*p && argc < max) {
		while (*p == ' ' || *p == '\t')
			p++;

		if (!*p)
			break;

		argv[argc++] = p;

		while (*p && *p != ' ' && *p != '\t')
			p++;

		if (*p)
			*p++ = '\0';
	}

	argv[argc] = NULL;
	return argc;
}

static void run_command(int argc, char **argv)
{
	if (!argc)
		return;

	if (!strcmp(argv[0], "help"))
		cmd_help();
	else if (!strcmp(argv[0], "uname"))
		cmd_uname();
	else if (!strcmp(argv[0], "pwd"))
		cmd_pwd(shell_cwd);
	else if (!strcmp(argv[0], "cd"))
		cmd_cd(shell_cwd, argc, argv);
	else if (!strcmp(argv[0], "ls"))
		cmd_ls(shell_cwd, argc, argv);
	else if (!strcmp(argv[0], "cat"))
		cmd_cat(shell_cwd, argc, argv);
	else if (!strcmp(argv[0], "echo"))
		cmd_echo(shell_cwd, argc, argv);
	else if (!strcmp(argv[0], "mkdir"))
		cmd_mkdir(shell_cwd, argc, argv);
	else if (!strcmp(argv[0], "touch"))
		cmd_touch(shell_cwd, argc, argv);
	else if (!strcmp(argv[0], "rm"))
		cmd_rm(shell_cwd, argc, argv);
	else if (!strcmp(argv[0], "stat"))
		cmd_stat(shell_cwd, argc, argv);
	else if (!strcmp(argv[0], "free"))
		cmd_free();
	else if (!strcmp(argv[0], "uptime"))
		cmd_uptime();
	else if (!strcmp(argv[0], "date"))
		cmd_date();
	else if (!strcmp(argv[0], "vmm"))
		cmd_vmm();
	else if (!strcmp(argv[0], "disk"))
		cmd_disk();
	else if (!strcmp(argv[0], "fatls"))
		cmd_fatls();
	else if (!strcmp(argv[0], "fatcat"))
		cmd_fatcat(shell_cwd, argc, argv);
	else if (!strcmp(argv[0], "fatput"))
		cmd_fatput(argc, argv);
	else if (!strcmp(argv[0], "fatfs"))
		cmd_fatfs();
	else if (!strcmp(argv[0], "ntfsw"))
		cmd_ntfsw();
	else if (!strcmp(argv[0], "settings"))
		cmd_settings(argc, argv);
	else if (!strcmp(argv[0], "persist"))
		cmd_persist();
	else if (!strcmp(argv[0], "log"))
			cmd_log();
	else if (!strcmp(argv[0], "pdata"))
		cmd_pdata(argc, argv);
	else if (!strcmp(argv[0], "bootinfo"))
		cmd_bootinfo();
	else if (!strcmp(argv[0], "user"))
		cmd_user(argc, argv);
	else if (!strcmp(argv[0], "ps"))
		cmd_ps();
	else if (!strcmp(argv[0], "hda"))
		cmd_hda();
	else if (!strcmp(argv[0], "beep"))
		cmd_beep(argc, argv);
	else if (!strcmp(argv[0], "net"))
		cmd_net();
	else if (!strcmp(argv[0], "route"))
		cmd_route(argc, argv);
	else if (!strcmp(argv[0], "ping"))
		cmd_ping(argc, argv);
	else if (!strcmp(argv[0], "udp"))
		cmd_udp(argc, argv);
	else if (!strcmp(argv[0], "dhcp"))
		cmd_dhcp(argc, argv);
	else if (!strcmp(argv[0], "tcp"))
		cmd_tcp(argc, argv);
	else if (!strcmp(argv[0], "dns"))
		cmd_dns(argc, argv);
	else if (!strcmp(argv[0], "slab"))
		slab_print_stats();
	else if (!strcmp(argv[0], "clear"))
		console_clear();
	else if (!strcmp(argv[0], "reboot"))
		cmd_reboot();
	else if (!strcmp(argv[0], "poweroff"))
		cmd_poweroff();
	else
		printk("%s: command not found\n", argv[0]);
}

static void create_demo_files(void)
{
	struct inode *etc;
	struct inode *motd;

	etc = ramfs_lookup(ramfs_root(), "etc");
	if (!etc)
		etc = ramfs_create(ramfs_root(), "etc", S_IFDIR | 0755);

	if (!etc)
		return;

	motd = ramfs_lookup(etc, "motd");
	if (!motd)
		motd = ramfs_create(etc, "motd", S_IFREG | 0644);

	if (motd) {
		const char *text = "Welcome to IronOS.\n";

		vfs_write(motd, text, strlen(text), 0);
	}
}

static char shell_input[SHELL_LINE_MAX];
static size_t shell_input_len;

static void shell_print_prompt(void)
{
	char prompt[PATH_MAX];

	path_of(shell_cwd, prompt, sizeof(prompt));
	printk("ironos:%s # ", prompt);
}

void shell_begin(void)
{
	if (!shell_cwd)
		shell_init();

	printk("\nIronOS shell. Type 'help' for a list of commands.\n");
	shell_print_prompt();
}

/*
 * Character-at-a-time front end used by the GUI loop and by console
 * input.  A completed line is tokenized and dispatched through the same
 * table as shell_run().
 */
void shell_feed_char(char c)
{
	char *argv[SHELL_ARG_MAX + 1];
	int argc;

	if (c == '\r' || c == '\n') {
		printk("\n");
		shell_input[shell_input_len] = '\0';
		argc = shell_tokenize(shell_input, argv, SHELL_ARG_MAX);
		run_command(argc, argv);
		shell_input_len = 0;
		shell_print_prompt();
		return;
	}

	if (c == '\b' || c == 127) {
		if (shell_input_len) {
			shell_input_len--;
			shell_input[shell_input_len] = '\0';
			printk("\b \b");
		}
		return;
	}

	if (c >= 32 && c < 127 && shell_input_len + 1 < sizeof(shell_input)) {
		shell_input[shell_input_len++] = c;
		printk("%c", c);
	}
}

void shell_init(void)
{
	shell_cwd = ramfs_root();
	create_demo_files();
}

void shell_run(void)
{
	char line[SHELL_LINE_MAX];
	char *argv[SHELL_ARG_MAX + 1];

	printk("\nIronOS shell. Type 'help' for a list of commands.\n");

	for (;;) {
		char prompt[PATH_MAX];
		int argc;

		path_of(shell_cwd, prompt, sizeof(prompt));
		printk("ironos:%s # ", prompt);

		shell_readline(line, sizeof(line));
		argc = shell_tokenize(line, argv, SHELL_ARG_MAX);
		run_command(argc, argv);
	}
}
