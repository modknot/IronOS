/* SPDX-License-Identifier: GPL-2.0 */

#include <asm/io.h>
#include <kernel/auth.h>
#include <kernel/console.h>
#include <kernel/errno.h>
#include <kernel/fs.h>
#include <kernel/keyboard.h>
#include <kernel/mm.h>
#include <kernel/proc.h>
#include <kernel/printk.h>
#include <kernel/rtc.h>
#include <kernel/sched.h>
#include <kernel/security.h>
#include <kernel/shell.h>
#include <kernel/string.h>
#include <kernel/timer.h>
#include <kernel/types.h>
#include <kernel/uart.h>
#include <kernel/usb.h>

#include "shell.h"

struct inode *shell_cwd;

enum shell_auth_state {
	SHELL_AUTH_BLOCKED,
	SHELL_AUTH_SETUP_PASSWORD,
	SHELL_AUTH_SETUP_CONFIRM,
	SHELL_AUTH_LOGIN_NAME,
	SHELL_AUTH_LOGIN_PASSWORD,
	SHELL_AUTH_SU_PASSWORD,
	SHELL_AUTH_SUDO_PASSWORD,
	SHELL_AUTH_USERADD_PASSWORD,
	SHELL_AUTH_PASSWD_OLD,
	SHELL_AUTH_PASSWD_NEW,
	SHELL_AUTH_PASSWD_CONFIRM,
	SHELL_AUTHENTICATED,
};

static enum shell_auth_state shell_auth_state = SHELL_AUTH_BLOCKED;
static u32 shell_fg_pid;
static int shell_fg_arming;
static char shell_fg_name[TASK_NAME_LEN + 8];
static char shell_fg_input[SHELL_LINE_MAX];
static size_t shell_fg_input_len;
static int shell_fg_input_ready;

static void shell_print_prompt(void);

void shell_job_prepare(void)
{
	shell_fg_arming = 1;
}

void shell_job_cancel(void)
{
	shell_fg_arming = 0;
}

void shell_job_start(u32 pid, const char *name)
{
	shell_fg_arming = 0;
	if (shell_fg_pid != pid) {
		shell_fg_pid = pid;
		shell_fg_input_len = 0;
		shell_fg_input_ready = 0;
		shell_fg_input[0] = '\0';
	}
	strncpy(shell_fg_name, name ? name : "program",
		sizeof(shell_fg_name) - 1);
	shell_fg_name[sizeof(shell_fg_name) - 1] = '\0';
}

int shell_fg_read(u32 pid, char *buf, size_t size)
{
	size_t count;

	if (!shell_fg_pid && shell_fg_arming) {
		shell_fg_pid = pid;
		shell_fg_arming = 0;
	}
	if (!shell_fg_pid || pid != shell_fg_pid)
		return -1;
	if (!shell_fg_input_ready)
		return 0;
	count = shell_fg_input_len;
	if (count > size)
		count = size;
	if (count)
		memcpy(buf, shell_fg_input, count);
	shell_fg_input_len = 0;
	shell_fg_input_ready = 0;
	shell_fg_input[0] = '\0';
	return (int)count;
}

int shell_job_active(void)
{
	return shell_fg_pid != 0;
}

void shell_interrupt_foreground(void)
{
	if (!shell_fg_pid) {
		printk("^C\n");
		return;
	}
	printk("^C\n");
	task_signal(shell_fg_pid, 2);
}

void shell_job_tick(void)
{
	u32 code = 0;
	long r;

	if (!shell_fg_pid)
		return;
	r = task_try_wait_child(shell_fg_pid, &code);
	if (r == 0)
		return;
	if (r > 0)
		printk("run: %s exited with code %u\n", shell_fg_name, code);
	shell_fg_pid = 0;
	shell_fg_name[0] = '\0';
	shell_fg_input_len = 0;
	shell_fg_input_ready = 0;
	shell_print_prompt();
}
static char auth_name[AUTH_NAME_MAX + 1];
static char auth_target[AUTH_NAME_MAX + 1];
static char auth_pending_user[AUTH_NAME_MAX + 1];
static char auth_password[AUTH_PASSWORD_MAX + 1];
static char auth_new_password[AUTH_PASSWORD_MAX + 1];
static char sudo_command[SHELL_LINE_MAX];
static int auth_database_error;
static u32 auth_failures;
static unsigned int auth_lock_until;

static int shell_secret_input(void)
{
	return shell_auth_state == SHELL_AUTH_SETUP_PASSWORD ||
	       shell_auth_state == SHELL_AUTH_SETUP_CONFIRM ||
	       shell_auth_state == SHELL_AUTH_LOGIN_PASSWORD ||
	       shell_auth_state == SHELL_AUTH_SU_PASSWORD ||
	       shell_auth_state == SHELL_AUTH_SUDO_PASSWORD ||
	       shell_auth_state == SHELL_AUTH_USERADD_PASSWORD ||
	       shell_auth_state == SHELL_AUTH_PASSWD_OLD ||
	       shell_auth_state == SHELL_AUTH_PASSWD_NEW ||
	       shell_auth_state == SHELL_AUTH_PASSWD_CONFIRM;
}

static void shell_set_credentials(const struct security_cred *credentials)
{
	struct security_cred *current = security_current_cred();

	if (current)
		*current = *credentials;
}

static void shell_clear_credentials(void)
{
	struct security_cred credentials;

	memset(&credentials, 0, sizeof(credentials));
	credentials.uid = 65534;
	credentials.gid = 65534;
	strncpy(credentials.domain, "user_t", sizeof(credentials.domain) - 1);
	shell_set_credentials(&credentials);
	memset(auth_name, 0, sizeof(auth_name));
	shell_auth_state = SHELL_AUTH_LOGIN_NAME;
}

static int shell_authenticate(const char *name, const char *password,
			      struct security_cred *credentials);

const char *shell_current_login(void)
{
	return auth_name;
}

int shell_verify_password(const char *password)
{
	struct security_cred credentials;

	if (!auth_name[0] || !password)
		return -EINVAL;
	return shell_authenticate(auth_name, password, &credentials);
}

static int shell_authenticate(const char *name, const char *password,
			      struct security_cred *credentials)
{
	unsigned int now = get_uptime_seconds();
	int ret;

	if ((int)(auth_lock_until - now) > 0)
		return -EBUSY;
	ret = auth_login(name, password, credentials);
	if (ret < 0) {
		auth_failures++;
		if (auth_failures >= 5) {
			auth_failures = 0;
			auth_lock_until = now + 30;
		}
		return ret;
	}
	auth_failures = 0;
	auth_lock_until = 0;
	return 0;
}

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
				if (!shell_secret_input())
					printk("\b \b");
			}
			continue;
		}

		if (c >= 32 && c < 127 && len + 1 < size) {
			buf[len++] = (char)c;
			if (!shell_secret_input())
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

	if (!strcmp(argv[0], "login")) {
		shell_clear_credentials();
		printk("logged out\n");
	} else if (!strcmp(argv[0], "logout") || !strcmp(argv[0], "exit")) {
		shell_clear_credentials();
		printk("logged out\n");
	} else if (!strcmp(argv[0], "su")) {
		const char *target = argc > 1 ? argv[1] : "root";

		if (strlen(target) > AUTH_NAME_MAX) {
			printk("su: invalid account name\n");
		} else if (security_current_cred()->uid == 0 &&
			   !strcmp(target, "root")) {
			printk("already root\n");
		} else {
			strncpy(auth_target, target, sizeof(auth_target) - 1);
			shell_auth_state = SHELL_AUTH_SU_PASSWORD;
			printk("password for %s: ", auth_target);
		}
	} else if (!strcmp(argv[0], "sudo")) {
		if (argc < 2) {
			printk("usage: sudo <command>\n");
		} else if (!strcmp(argv[1], "useradd") ||
			   !strcmp(argv[1], "passwd") ||
			   !strcmp(argv[1], "login") ||
			   !strcmp(argv[1], "logout") ||
			   !strcmp(argv[1], "exit") ||
			   !strcmp(argv[1], "su") ||
			   !strcmp(argv[1], "sudo")) {
			printk("sudo: interactive auth commands are unsupported; use su\n");
		} else if (security_current_cred()->uid == 0) {
			run_command(argc - 1, argv + 1);
		} else {
			shell_join_args(argc, argv, 1, sudo_command,
					sizeof(sudo_command));
			shell_auth_state = SHELL_AUTH_SUDO_PASSWORD;
			printk("root password: ");
		}
	} else if (!strcmp(argv[0], "useradd")) {
		if (argc != 2 || security_current_cred()->uid != 0 ||
		    strlen(argv[1]) > AUTH_NAME_MAX) {
			printk("usage: useradd <name> (root only)\n");
		} else {
			strncpy(auth_pending_user, argv[1],
				sizeof(auth_pending_user) - 1);
			shell_auth_state = SHELL_AUTH_USERADD_PASSWORD;
			printk("new password for %s: ", auth_pending_user);
		}
	} else if (!strcmp(argv[0], "userdel")) {
		if (argc != 2 || security_current_cred()->uid != 0) {
			printk("usage: userdel <name> (root only; home is retained)\n");
		} else {
			int ret = auth_delete_user(argv[1]);

			if (ret < 0)
				printk("userdel: failed (%d)\n", ret);
			else
				printk("user %s deleted; home directory retained\n",
				       argv[1]);
		}
	} else if (!strcmp(argv[0], "passwd")) {
		if (!auth_name[0]) {
			printk("passwd: no active account\n");
		} else {
			shell_auth_state = SHELL_AUTH_PASSWD_OLD;
			printk("current password: ");
		}
	} else if (!strcmp(argv[0], "whoami")) {
		printk("%s\n", auth_name[0] ? auth_name : "guest");
	} else if (!strcmp(argv[0], "help"))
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
	else if (!strcmp(argv[0], "rmdir"))
		cmd_rmdir(shell_cwd, argc, argv);
	else if (!strcmp(argv[0], "kill"))
		cmd_kill(argc, argv);
	else if (!strcmp(argv[0], "sleep"))
		cmd_sleep(argc, argv);
	else if (!strcmp(argv[0], "guiperf"))
		cmd_guiperf(argc, argv);
	else if (!strcmp(argv[0], "install"))
		cmd_install(shell_cwd, argc, argv);
	else if (!strcmp(argv[0], "pkg"))
		cmd_pkg(shell_cwd, argc, argv);
	else if (!strcmp(argv[0], "run"))
		cmd_run(argc, argv);
	else if (!strcmp(argv[0], "stat"))
		cmd_stat(shell_cwd, argc, argv);
	else if (!strcmp(argv[0], "chmod"))
		cmd_chmod(shell_cwd, argc, argv);
	else if (!strcmp(argv[0], "chown"))
		cmd_chown(shell_cwd, argc, argv);
	else if (!strcmp(argv[0], "id"))
		cmd_id();
	else if (!strcmp(argv[0], "umask"))
		cmd_umask(argc, argv);
	else if (!strcmp(argv[0], "label"))
		cmd_label(shell_cwd, argc, argv);
	else if (!strcmp(argv[0], "policy"))
		cmd_policy(shell_cwd, argc, argv);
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
	else if (!strcmp(argv[0], "fatls")) {
		if (security_current_cred()->uid == 0)
			cmd_fatls();
		else
			printk("fatls: requires root\n");
	} else if (!strcmp(argv[0], "fatcat")) {
		if (security_current_cred()->uid == 0)
			cmd_fatcat(shell_cwd, argc, argv);
		else
			printk("fatcat: requires root\n");
	}
	else if (!strcmp(argv[0], "fatput")) {
		if (security_current_cred()->uid == 0)
			cmd_fatput(argc, argv);
		else
			printk("fatput: requires root\n");
	}
	else if (!strcmp(argv[0], "fatfs")) {
		if (security_current_cred()->uid == 0)
			cmd_fatfs();
		else
			printk("fatfs: requires root\n");
	} else if (!strcmp(argv[0], "ntfsw")) {
		if (security_current_cred()->uid == 0)
			cmd_ntfsw();
		else
			printk("ntfsw: requires root\n");
	}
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
	else if (!strcmp(argv[0], "boottime"))
		cmd_boottime();
	else if (!strcmp(argv[0], "hw"))
		cmd_hw();
	else if (!strcmp(argv[0], "user"))
		cmd_user(argc, argv);
	else if (!strcmp(argv[0], "ps"))
		cmd_ps();
	else if (!strcmp(argv[0], "lock"))
		cmd_lock();
	else if (!strcmp(argv[0], "hda"))
		cmd_hda();
	else if (!strcmp(argv[0], "beep"))
		cmd_beep(argc, argv);
	else if (!strcmp(argv[0], "play"))
		cmd_play(argc, argv);
	else if (!strcmp(argv[0], "volume"))
		cmd_volume(argc, argv);
	else if (!strcmp(argv[0], "net"))
		cmd_net();
	else if (!strcmp(argv[0], "route"))
		cmd_route(argc, argv);
	else if (!strcmp(argv[0], "ping"))
		cmd_ping(argc, argv);
	else if (!strcmp(argv[0], "ping6"))
		cmd_ping6(argc, argv);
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
	else if (!strcmp(argv[0], "reboot")) {
		if (security_current_cred()->uid == 0)
			cmd_reboot();
		else
			printk("reboot: requires root\n");
	} else if (!strcmp(argv[0], "poweroff")) {
		if (security_current_cred()->uid == 0)
			cmd_poweroff();
		else
			printk("poweroff: requires root\n");
	}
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

	switch (shell_auth_state) {
	case SHELL_AUTH_BLOCKED:
		printk("authentication unavailable (error %d); attach a writable ext2 volume\n",
		       auth_database_error);
		return;
	case SHELL_AUTH_SETUP_PASSWORD:
		printk("first boot: set root password (8-63 chars): ");
		return;
	case SHELL_AUTH_SETUP_CONFIRM:
		printk("confirm root password: ");
		return;
	case SHELL_AUTH_LOGIN_NAME:
		printk("login name: ");
		return;
	case SHELL_AUTH_LOGIN_PASSWORD:
		printk("password: ");
		return;
	case SHELL_AUTH_SU_PASSWORD:
		printk("password for %s: ", auth_target);
		return;
	case SHELL_AUTH_SUDO_PASSWORD:
		printk("root password: ");
		return;
	case SHELL_AUTH_USERADD_PASSWORD:
		printk("new password for %s: ", auth_pending_user);
		return;
	case SHELL_AUTH_PASSWD_OLD:
		printk("current password: ");
		return;
	case SHELL_AUTH_PASSWD_NEW:
		printk("new password: ");
		return;
	case SHELL_AUTH_PASSWD_CONFIRM:
		printk("confirm new password: ");
		return;
	case SHELL_AUTHENTICATED:
		break;
	}
	path_of(shell_cwd, prompt, sizeof(prompt));
	printk("ironos:%s %c ", prompt,
	       security_current_cred()->uid == 0 ? '#' : '$');
}

static void shell_process_line(char *line)
{
	char *argv[SHELL_ARG_MAX + 1];
	struct security_cred credentials;
	int argc;
	int ret;

	if (shell_auth_state == SHELL_AUTH_BLOCKED) {
		printk("no commands are available until authentication storage is fixed\n");
		return;
	}
	if (shell_auth_state == SHELL_AUTHENTICATED) {
		argc = shell_tokenize(line, argv, SHELL_ARG_MAX);
		run_command(argc, argv);
		return;
	}

	switch (shell_auth_state) {
	case SHELL_AUTH_SETUP_PASSWORD:
		if (strlen(line) < 8 || strlen(line) > AUTH_PASSWORD_MAX) {
			printk("password must be 8-63 characters\n");
			break;
		}
		strncpy(auth_password, line, sizeof(auth_password) - 1);
		shell_auth_state = SHELL_AUTH_SETUP_CONFIRM;
		break;
	case SHELL_AUTH_SETUP_CONFIRM:
		if (strcmp(auth_password, line)) {
			memset(auth_password, 0, sizeof(auth_password));
			shell_auth_state = SHELL_AUTH_SETUP_PASSWORD;
			printk("passwords do not match\n");
			break;
		}
		ret = auth_root_setup(auth_password);
		memset(auth_password, 0, sizeof(auth_password));
		if (ret < 0) {
			auth_database_error = ret;
			shell_auth_state = SHELL_AUTH_BLOCKED;
			printk("could not save root credentials: %d\n", ret);
		} else {
			shell_auth_state = SHELL_AUTH_LOGIN_NAME;
			printk("root password saved\n");
		}
		break;
	case SHELL_AUTH_LOGIN_NAME:
		if (!line[0] || strlen(line) > AUTH_NAME_MAX) {
			printk("invalid login name\n");
			break;
		}
		memset(auth_name, 0, sizeof(auth_name));
		strncpy(auth_name, line, sizeof(auth_name) - 1);
		shell_auth_state = SHELL_AUTH_LOGIN_PASSWORD;
		break;
	case SHELL_AUTH_LOGIN_PASSWORD:
		ret = shell_authenticate(auth_name, line, &credentials);
		if (ret < 0) {
			memset(auth_name, 0, sizeof(auth_name));
			printk("login incorrect\n");
			shell_auth_state = SHELL_AUTH_LOGIN_NAME;
		} else {
			shell_set_credentials(&credentials);
			shell_auth_state = SHELL_AUTHENTICATED;
			printk("welcome, %s\n", auth_name);
		}
		break;
	case SHELL_AUTH_SU_PASSWORD:
		ret = shell_authenticate(auth_target, line, &credentials);
		if (ret < 0) {
			printk("su: authentication failed\n");
		} else {
			shell_set_credentials(&credentials);
			strncpy(auth_name, auth_target, sizeof(auth_name) - 1);
			shell_auth_state = SHELL_AUTHENTICATED;
			printk("switched to %s\n", auth_name);
		}
		break;
	case SHELL_AUTH_SUDO_PASSWORD:
		ret = shell_authenticate("root", line, &credentials);
		if (ret < 0) {
			printk("sudo: authentication failed\n");
		} else {
			struct security_cred original = *security_current_cred();
			char original_name[sizeof(auth_name)];

			shell_set_credentials(&credentials);
			memcpy(original_name, auth_name, sizeof(auth_name));
			strcpy(auth_name, "root");
			shell_auth_state = SHELL_AUTHENTICATED;
			argc = shell_tokenize(sudo_command, argv, SHELL_ARG_MAX);
			run_command(argc, argv);
			shell_set_credentials(&original);
			memcpy(auth_name, original_name, sizeof(auth_name));
			memset(sudo_command, 0, sizeof(sudo_command));
		}
		break;
	case SHELL_AUTH_USERADD_PASSWORD:
		if (strlen(line) > AUTH_PASSWORD_MAX) {
			printk("useradd: password must be at most 63 characters\n");
			memset(auth_pending_user, 0, sizeof(auth_pending_user));
			shell_auth_state = SHELL_AUTHENTICATED;
			break;
		}
		strncpy(auth_password, line, sizeof(auth_password) - 1);
		ret = auth_add_user(auth_pending_user, auth_password);
		memset(auth_password, 0, sizeof(auth_password));
		if (ret < 0)
			printk("useradd: failed (%d)\n", ret);
		else
			printk("user %s created\n", auth_pending_user);
		memset(auth_pending_user, 0, sizeof(auth_pending_user));
		shell_auth_state = SHELL_AUTHENTICATED;
		break;
	case SHELL_AUTH_PASSWD_OLD:
		if (strlen(line) > AUTH_PASSWORD_MAX) {
			printk("passwd: invalid current password\n");
			shell_auth_state = SHELL_AUTHENTICATED;
			break;
		}
		strncpy(auth_password, line, sizeof(auth_password) - 1);
		shell_auth_state = SHELL_AUTH_PASSWD_NEW;
		break;
	case SHELL_AUTH_PASSWD_NEW:
		if (strlen(line) < 8 || strlen(line) > AUTH_PASSWORD_MAX) {
			printk("password must be 8-63 characters\n");
			memset(auth_password, 0, sizeof(auth_password));
			shell_auth_state = SHELL_AUTH_PASSWD_OLD;
			break;
		}
		strncpy(auth_new_password, line, sizeof(auth_new_password) - 1);
		shell_auth_state = SHELL_AUTH_PASSWD_CONFIRM;
		break;
	case SHELL_AUTH_PASSWD_CONFIRM:
		if (strcmp(auth_new_password, line)) {
			printk("passwords do not match\n");
			memset(auth_new_password, 0, sizeof(auth_new_password));
			shell_auth_state = SHELL_AUTH_PASSWD_NEW;
			break;
		}
		ret = auth_change_password(auth_name, auth_password,
					   auth_new_password);
		if (ret < 0)
			printk("passwd: update failed (%d)\n", ret);
		else
			printk("password updated\n");
		memset(auth_password, 0, sizeof(auth_password));
		memset(auth_new_password, 0, sizeof(auth_new_password));
		shell_auth_state = SHELL_AUTHENTICATED;
		break;
	default:
		break;
	}
}

void shell_begin(void)
{
	if (!shell_cwd)
		shell_init();

	printk("\nIronOS secure shell. Type 'help' after login.\n");
	shell_print_prompt();
}

/*
 * Character-at-a-time front end used by the GUI loop and by console
 * input.  A completed line is tokenized and dispatched through the same
 * table as shell_run().
 */
void shell_feed_char(char c)
{
	if (c == 3) {
		shell_interrupt_foreground();
		return;
	}
	if (shell_fg_pid) {
		if (c == '\r' || c == '\n') {
			printk("\n");
			if (!shell_fg_input_ready) {
				if (shell_fg_input_len + 1 < sizeof(shell_fg_input))
					shell_fg_input[shell_fg_input_len++] = '\n';
				shell_fg_input_ready = 1;
			}
		} else if (c == '\b' || c == 127) {
			if (!shell_fg_input_ready && shell_fg_input_len) {
				shell_fg_input_len--;
				printk("\b \b");
			}
		} else if (c >= 32 && c < 127 && !shell_fg_input_ready &&
			   shell_fg_input_len + 2 < sizeof(shell_fg_input)) {
			shell_fg_input[shell_fg_input_len++] = c;
			printk("%c", c);
		}
		return;
	}
	if (c == '\r' || c == '\n') {
		printk("\n");
		shell_input[shell_input_len] = '\0';
		shell_process_line(shell_input);
		shell_input_len = 0;
		memset(shell_input, 0, sizeof(shell_input));
		if (!shell_fg_pid)
			shell_print_prompt();
		return;
	}

	if (c == '\b' || c == 127) {
		if (shell_input_len) {
			shell_input_len--;
			shell_input[shell_input_len] = '\0';
			if (!shell_secret_input())
				printk("\b \b");
		}
		return;
	}

	if (c >= 32 && c < 127 && shell_input_len + 1 < sizeof(shell_input)) {
		shell_input[shell_input_len++] = c;
		if (!shell_secret_input())
			printk("%c", c);
	}
}

void shell_init(void)
{
	int status;

	shell_cwd = ramfs_root();
	create_demo_files();
	status = auth_database_load();
	shell_clear_credentials();
	auth_database_error = status;
	if (!status)
		shell_auth_state = SHELL_AUTH_LOGIN_NAME;
	else if (status == -ENOENT)
		shell_auth_state = SHELL_AUTH_SETUP_PASSWORD;
	else
		shell_auth_state = SHELL_AUTH_BLOCKED;
}

void shell_run(void)
{
	char line[SHELL_LINE_MAX];

	if (!shell_cwd)
		shell_init();
	printk("\nIronOS secure shell. Type 'help' after login.\n");

	for (;;) {
		shell_print_prompt();
		shell_readline(line, sizeof(line));
		shell_process_line(line);
		memset(line, 0, sizeof(line));
	}
}
