/* SPDX-License-Identifier: GPL-2.0 */

#include <ironos/io/io.h>
#include <ironos/io/auth.h>
#include <ironos/io/console.h>
#include <ironos/io/errno.h>
#include <ironos/io/fs.h>
#include <ironos/io/memory.h>
#include <ironos/io/print.h>
#include <ironos/io/process.h>
#include <ironos/io/auth.h>
#include <ironos/io/shell.h>
#include <ironos/io/string.h>
#include <ironos/io/time.h>

#include "shell.h"

void shell_init(void);

struct io_node *shell_cwd;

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
static char shell_fg_name[IO_PROCESS_NAME_MAX + 8];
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
	io_tty_set_foreground((uint32_t)io_getpid());
}

void shell_job_start(u32 pid, const char *name)
{
	shell_fg_arming = 0;
	io_tty_set_foreground(pid);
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
		io_print("^C\n");
		return;
	}
	io_print("^C\n");
	io_kill(shell_fg_pid, 2);
}

void shell_job_tick(void)
{
	u32 code = 0;
	long r;

	if (!shell_fg_pid)
		return;
	r = io_try_wait(shell_fg_pid, &code);
	if (r == 0)
		return;
	if (r > 0) {
		if (code == 130)
			io_print("^C\n");
		io_print("run: %s exited with code %u\n", shell_fg_name, code);
	}
	shell_fg_pid = 0;
	io_tty_set_foreground((uint32_t)io_getpid());
	shell_fg_name[0] = '\0';
	shell_fg_input_len = 0;
	shell_fg_input_ready = 0;
	shell_print_prompt();
}
static char auth_name[IO_AUTH_NAME_MAX + 1];
static char auth_target[IO_AUTH_NAME_MAX + 1];
static char auth_pending_user[IO_AUTH_NAME_MAX + 1];
static char auth_password[IO_AUTH_PASSWORD_MAX + 1];
static char auth_new_password[IO_AUTH_PASSWORD_MAX + 1];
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

static void shell_set_credentials(const struct io_cred *credentials)
{
	(void)io_auth_apply(credentials);
}

static void shell_clear_credentials(void)
{
	struct io_cred credentials;

	memset(&credentials, 0, sizeof(credentials));
	credentials.uid = 65534;
	credentials.gid = 65534;
	strncpy(credentials.domain, "user_t", sizeof(credentials.domain) - 1);
	shell_set_credentials(&credentials);
	(void)io_tty_set_login("");
	memset(auth_name, 0, sizeof(auth_name));
	shell_auth_state = SHELL_AUTH_LOGIN_NAME;
}

static int shell_authenticate(const char *name, const char *password,
			      struct io_cred *credentials);

const char *shell_current_login(void)
{
	return auth_name;
}

int shell_verify_password(const char *password)
{
	if (!auth_name[0] || !password)
		return -EINVAL;
	return (int)io_auth_verify_current(password);
}

static int shell_authenticate(const char *name, const char *password,
			      struct io_cred *credentials)
{
	unsigned int now = io_uptime_seconds();
	int ret;

	if ((int)(auth_lock_until - now) > 0)
		return -EBUSY;
	ret = io_auth_login(name, password, credentials);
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

void path_of(struct io_node *inode, char *buf, size_t size)
{
	const char *path = inode && inode->path[0] ? inode->path : "/";

	if (!size)
		return;
	strncpy(buf, path, size - 1);
	buf[size - 1] = '\0';
}

static int shell_readline(char *buf, size_t size)
{
	size_t len = 0;
	char ch;
	long n;

	for (;;) {
		n = io_console_poll(&ch, 1);
		if (n <= 0) {
			io_sleep(5);
			continue;
		}
		if (ch == '\r' || ch == '\n') {
			buf[len] = '\0';
			io_print("\n");
			return (int)len;
		}
		if (ch == '\b' || ch == 127) {
			if (len) {
				len--;
				buf[len] = '\0';
				if (!shell_secret_input())
					io_print("\b \b");
			}
			continue;
		}
		if (ch >= 32 && ch < 127 && len + 1 < size) {
			buf[len++] = ch;
			if (!shell_secret_input())
				io_print("%c", ch);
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

void shell_run_argv(int argc, char **argv)
{
	if (!argc)
		return;
	shell_last_status = 0;

	if (!strcmp(argv[0], "login")) {
		shell_clear_credentials();
		io_print("logged out\n");
	} else if (!strcmp(argv[0], "logout") || !strcmp(argv[0], "exit")) {
		shell_clear_credentials();
		io_print("logged out\n");
	} else if (!strcmp(argv[0], "su")) {
		const char *target = argc > 1 ? argv[1] : IO_AUTH_ROOT_NAME;

		if (strlen(target) > IO_AUTH_NAME_MAX) {
			io_print("su: invalid account name\n");
		} else if (io_auth_cred()->uid == 0 &&
			   !strcmp(target, IO_AUTH_ROOT_NAME)) {
			io_print("already overlord\n");
		} else {
			strncpy(auth_target, target, sizeof(auth_target) - 1);
			shell_auth_state = SHELL_AUTH_SU_PASSWORD;
			io_print("password for %s: ", auth_target);
		}
	} else if (!strcmp(argv[0], "sudo")) {
		if (argc < 2) {
			io_print("usage: sudo <command>\n");
		} else if (!strcmp(argv[1], "useradd") ||
			   !strcmp(argv[1], "passwd") ||
			   !strcmp(argv[1], "login") ||
			   !strcmp(argv[1], "logout") ||
			   !strcmp(argv[1], "exit") ||
			   !strcmp(argv[1], "su") ||
			   !strcmp(argv[1], "sudo")) {
			io_print("sudo: interactive auth commands are unsupported; use su\n");
		} else if (io_auth_cred()->uid == 0) {
			shell_run_argv(argc - 1, argv + 1);
		} else {
			shell_join_args(argc, argv, 1, sudo_command,
					sizeof(sudo_command));
			shell_auth_state = SHELL_AUTH_SUDO_PASSWORD;
			io_print("overlord password: ");
		}
	} else if (!strcmp(argv[0], "useradd")) {
		if (argc != 2 || io_auth_cred()->uid != 0 ||
		    strlen(argv[1]) > IO_AUTH_NAME_MAX) {
			io_print("usage: useradd <name> (overlord only)\n");
		} else {
			strncpy(auth_pending_user, argv[1],
				sizeof(auth_pending_user) - 1);
			shell_auth_state = SHELL_AUTH_USERADD_PASSWORD;
			io_print("new password for %s: ", auth_pending_user);
		}
	} else if (!strcmp(argv[0], "userdel")) {
		if (argc != 2 || io_auth_cred()->uid != 0) {
			io_print("usage: userdel <name> (overlord only; home is retained)\n");
		} else {
			int ret = io_auth_delete_user(argv[1]);

			if (ret < 0)
				io_print("userdel: failed (%d)\n", ret);
			else
				io_print("user %s deleted; home directory retained\n",
				       argv[1]);
		}
	} else if (!strcmp(argv[0], "passwd")) {
		if (!auth_name[0]) {
			io_print("passwd: no active account\n");
		} else {
			shell_auth_state = SHELL_AUTH_PASSWD_OLD;
			io_print("current password: ");
		}
	} else if (!strcmp(argv[0], "whoami")) {
		io_print("%s\n", auth_name[0] ? auth_name : "guest");
	} else if (!strcmp(argv[0], "test") || !strcmp(argv[0], "[")) {
		(void)shell_cmd_test(argc, argv);
	} else if (!strcmp(argv[0], "sh")) {
		if (argc >= 3 && !strcmp(argv[1], "-c")) {
			char script[SHELL_LINE_MAX + 1];

			strncpy(script, argv[2], SHELL_LINE_MAX);
			script[SHELL_LINE_MAX] = '\0';
			(void)shell_exec_line(script);
		} else if (argc >= 2) {
			(void)shell_run_script(argv[1]);
		} else {
			io_print("usage: sh [-c command | script]\n");
		}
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
	else if (!strcmp(argv[0], "cp"))
		cmd_cp(shell_cwd, argc, argv);
	else if (!strcmp(argv[0], "mv"))
		cmd_mv(shell_cwd, argc, argv);
	else if (!strcmp(argv[0], "du"))
		cmd_du(shell_cwd, argc, argv);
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
		if (io_auth_cred()->uid == 0)
			cmd_fatls();
		else
			io_print("fatls: requires overlord\n");
	} else if (!strcmp(argv[0], "fatcat")) {
		if (io_auth_cred()->uid == 0)
			cmd_fatcat(shell_cwd, argc, argv);
		else
			io_print("fatcat: requires overlord\n");
	}
	else if (!strcmp(argv[0], "fatput")) {
		if (io_auth_cred()->uid == 0)
			cmd_fatput(argc, argv);
		else
			io_print("fatput: requires overlord\n");
	}
	else if (!strcmp(argv[0], "fatfs")) {
		if (io_auth_cred()->uid == 0)
			cmd_fatfs();
		else
			io_print("fatfs: requires overlord\n");
	} else if (!strcmp(argv[0], "ntfsw")) {
		if (io_auth_cred()->uid == 0)
			cmd_ntfsw();
		else
			io_print("ntfsw: requires overlord\n");
	}
	else if (!strcmp(argv[0], "settings"))
		cmd_settings(argc, argv);
	else if (!strcmp(argv[0], "persist"))
		cmd_persist();
	else if (!strcmp(argv[0], "log"))
			cmd_log();
	else if (!strcmp(argv[0], "crash"))
		cmd_crash(argc, argv);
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
	else if (!strcmp(argv[0], "tcpstream"))
		cmd_tcpstream(argc, argv);
	else if (!strcmp(argv[0], "dns"))
		cmd_dns(argc, argv);
	else if (!strcmp(argv[0], "dns6"))
		cmd_dns6(argc, argv);
	else if (!strcmp(argv[0], "fw"))
		cmd_fw(argc, argv);
	else if (!strcmp(argv[0], "vnc"))
		cmd_vnc(argc, argv);
	else if (!strcmp(argv[0], "ntp"))
		cmd_ntp(argc, argv);
	else if (!strcmp(argv[0], "slab"))
		io_slab_print_stats();
	else if (!strcmp(argv[0], "clear"))
		io_console_clear();
	else if (!strcmp(argv[0], "reboot")) {
		if (io_auth_cred()->uid == 0)
			cmd_reboot();
		else
			io_print("reboot: requires overlord\n");
	} else if (!strcmp(argv[0], "audit")) {
		cmd_audit(argc, argv);
	} else if (!strcmp(argv[0], "clip")) {
		cmd_clip(argc, argv);
	} else if (!strcmp(argv[0], "sync")) {
		cmd_sync();
	} else if (!strcmp(argv[0], "df")) {
		cmd_df();
	} else if (!strcmp(argv[0], "poweroff")) {
		if (io_auth_cred()->uid == 0)
			cmd_poweroff();
		else
			io_print("poweroff: requires overlord\n");
	} else if (!strcmp(argv[0], "suspend")) {
		if (io_auth_cred()->uid == 0)
			cmd_suspend();
		else
			io_print("suspend: requires overlord\n");
	}
	else
		io_print("%s: command not found\n", argv[0]);
}

static void create_demo_files(void)
{
	struct io_node *etc;
	struct io_node *motd;

	etc = io_fs_root_lookup(io_fs_root(), "etc");
	if (!etc)
		etc = io_fs_root_create(io_fs_root(), "etc", IO_NODE_DIR | 0755);

	if (!etc)
		return;

	motd = io_fs_root_lookup(etc, "motd");
	if (!motd)
		motd = io_fs_root_create(etc, "motd", IO_NODE_FILE | 0644);

	if (motd) {
		const char *text = "Welcome to IronOS.\n";

		io_fs_write_at(motd, text, strlen(text), 0);
	}
}

static char shell_input[SHELL_LINE_MAX];
static size_t shell_input_len;

static void shell_print_prompt(void)
{
	char prompt[IO_PATH_MAX];

	switch (shell_auth_state) {
	case SHELL_AUTH_BLOCKED:
		io_print("authentication unavailable (error %d); attach a writable ext2 volume\n",
		       auth_database_error);
		return;
	case SHELL_AUTH_SETUP_PASSWORD:
		io_print("first boot: set overlord password (8-63 chars): ");
		return;
	case SHELL_AUTH_SETUP_CONFIRM:
		io_print("confirm overlord password: ");
		return;
	case SHELL_AUTH_LOGIN_NAME:
		io_print("login name: ");
		return;
	case SHELL_AUTH_LOGIN_PASSWORD:
		io_print("password: ");
		return;
	case SHELL_AUTH_SU_PASSWORD:
		io_print("password for %s: ", auth_target);
		return;
	case SHELL_AUTH_SUDO_PASSWORD:
		io_print("overlord password: ");
		return;
	case SHELL_AUTH_USERADD_PASSWORD:
		io_print("new password for %s: ", auth_pending_user);
		return;
	case SHELL_AUTH_PASSWD_OLD:
		io_print("current password: ");
		return;
	case SHELL_AUTH_PASSWD_NEW:
		io_print("new password: ");
		return;
	case SHELL_AUTH_PASSWD_CONFIRM:
		io_print("confirm new password: ");
		return;
	case SHELL_AUTHENTICATED:
		break;
	}
	path_of(shell_cwd, prompt, sizeof(prompt));
	io_print("ironos:%s %c ", prompt,
	       io_auth_cred()->uid == 0 ? '#' : '$');
}

static void shell_process_line(char *line)
{
	char *argv[SHELL_ARG_MAX + 1];
	struct io_cred credentials;
	int argc;
	int ret;

	if (shell_auth_state == SHELL_AUTH_BLOCKED) {
		io_print("no commands are available until authentication storage is fixed\n");
		return;
	}
	if (shell_auth_state == SHELL_AUTHENTICATED) {
		(void)shell_exec_line(line);
		return;
	}

	switch (shell_auth_state) {
	case SHELL_AUTH_SETUP_PASSWORD:
		if (strlen(line) < 8 || strlen(line) > IO_AUTH_PASSWORD_MAX) {
			io_print("password must be 8-63 characters\n");
			break;
		}
		strncpy(auth_password, line, sizeof(auth_password) - 1);
		shell_auth_state = SHELL_AUTH_SETUP_CONFIRM;
		break;
	case SHELL_AUTH_SETUP_CONFIRM:
		if (strcmp(auth_password, line)) {
			memset(auth_password, 0, sizeof(auth_password));
			shell_auth_state = SHELL_AUTH_SETUP_PASSWORD;
			io_print("passwords do not match\n");
			break;
		}
		ret = io_auth_root_setup(auth_password);
		memset(auth_password, 0, sizeof(auth_password));
		if (ret < 0) {
			auth_database_error = ret;
			shell_auth_state = SHELL_AUTH_BLOCKED;
			io_print("could not save overlord credentials: %d\n", ret);
		} else {
			shell_auth_state = SHELL_AUTH_LOGIN_NAME;
			io_print("overlord password saved\n");
		}
		break;
	case SHELL_AUTH_LOGIN_NAME:
		if (!line[0] || strlen(line) > IO_AUTH_NAME_MAX) {
			io_print("invalid login name\n");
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
			io_print("login incorrect\n");
			shell_auth_state = SHELL_AUTH_LOGIN_NAME;
		} else {
			shell_set_credentials(&credentials);
			shell_auth_state = SHELL_AUTHENTICATED;
			io_print("welcome, %s\n", auth_name);
		}
		break;
	case SHELL_AUTH_SU_PASSWORD:
		ret = shell_authenticate(auth_target, line, &credentials);
		if (ret < 0) {
			io_print("su: authentication failed\n");
		} else {
			shell_set_credentials(&credentials);
			strncpy(auth_name, auth_target, sizeof(auth_name) - 1);
			shell_auth_state = SHELL_AUTHENTICATED;
			io_print("switched to %s\n", auth_name);
		}
		break;
	case SHELL_AUTH_SUDO_PASSWORD:
		ret = shell_authenticate(IO_AUTH_ROOT_NAME, line, &credentials);
		if (ret < 0) {
			io_print("sudo: authentication failed\n");
		} else {
			struct io_cred original = *io_auth_cred();
			char original_name[sizeof(auth_name)];

			shell_set_credentials(&credentials);
			memcpy(original_name, auth_name, sizeof(auth_name));
			strcpy(auth_name, IO_AUTH_ROOT_NAME);
			shell_auth_state = SHELL_AUTHENTICATED;
			argc = shell_tokenize(sudo_command, argv, SHELL_ARG_MAX);
			shell_run_argv(argc, argv);
			shell_set_credentials(&original);
			memcpy(auth_name, original_name, sizeof(auth_name));
			memset(sudo_command, 0, sizeof(sudo_command));
		}
		break;
	case SHELL_AUTH_USERADD_PASSWORD:
		if (strlen(line) > IO_AUTH_PASSWORD_MAX) {
			io_print("useradd: password must be at most 63 characters\n");
			memset(auth_pending_user, 0, sizeof(auth_pending_user));
			shell_auth_state = SHELL_AUTHENTICATED;
			break;
		}
		strncpy(auth_password, line, sizeof(auth_password) - 1);
		ret = io_auth_add_user(auth_pending_user, auth_password);
		memset(auth_password, 0, sizeof(auth_password));
		if (ret < 0)
			io_print("useradd: failed (%d)\n", ret);
		else
			io_print("user %s created\n", auth_pending_user);
		memset(auth_pending_user, 0, sizeof(auth_pending_user));
		shell_auth_state = SHELL_AUTHENTICATED;
		break;
	case SHELL_AUTH_PASSWD_OLD:
		if (strlen(line) > IO_AUTH_PASSWORD_MAX) {
			io_print("passwd: invalid current password\n");
			shell_auth_state = SHELL_AUTHENTICATED;
			break;
		}
		strncpy(auth_password, line, sizeof(auth_password) - 1);
		shell_auth_state = SHELL_AUTH_PASSWD_NEW;
		break;
	case SHELL_AUTH_PASSWD_NEW:
		if (strlen(line) < 8 || strlen(line) > IO_AUTH_PASSWORD_MAX) {
			io_print("password must be 8-63 characters\n");
			memset(auth_password, 0, sizeof(auth_password));
			shell_auth_state = SHELL_AUTH_PASSWD_OLD;
			break;
		}
		strncpy(auth_new_password, line, sizeof(auth_new_password) - 1);
		shell_auth_state = SHELL_AUTH_PASSWD_CONFIRM;
		break;
	case SHELL_AUTH_PASSWD_CONFIRM:
		if (strcmp(auth_new_password, line)) {
			io_print("passwords do not match\n");
			memset(auth_new_password, 0, sizeof(auth_new_password));
			shell_auth_state = SHELL_AUTH_PASSWD_NEW;
			break;
		}
		ret = io_auth_change_password(auth_name, auth_password,
					   auth_new_password);
		if (ret < 0)
			io_print("passwd: update failed (%d)\n", ret);
		else
			io_print("password updated\n");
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

	io_print("\nIronOS secure shell. Type 'help' after login.\n");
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
			io_print("\n");
			if (!shell_fg_input_ready) {
				if (shell_fg_input_len + 1 < sizeof(shell_fg_input))
					shell_fg_input[shell_fg_input_len++] = '\n';
				shell_fg_input_ready = 1;
			}
		} else if (c == '\b' || c == 127) {
			if (!shell_fg_input_ready && shell_fg_input_len) {
				shell_fg_input_len--;
				io_print("\b \b");
			}
		} else if (c >= 32 && c < 127 && !shell_fg_input_ready &&
			   shell_fg_input_len + 2 < sizeof(shell_fg_input)) {
			shell_fg_input[shell_fg_input_len++] = c;
			io_print("%c", c);
		}
		return;
	}
	if (c == '\r' || c == '\n') {
		io_print("\n");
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
				io_print("\b \b");
		}
		return;
	}

	if (c >= 32 && c < 127 && shell_input_len + 1 < sizeof(shell_input)) {
		shell_input[shell_input_len++] = c;
		if (!shell_secret_input())
			io_print("%c", c);
	}
}

void shell_init(void)
{
	int status;

	shell_cwd = io_fs_root();
	create_demo_files();
	status = io_auth_database_load();
	shell_clear_credentials();
	auth_database_error = status;
	if (!status)
		shell_auth_state = SHELL_AUTH_LOGIN_NAME;
	else if (status == -ENOENT)
		shell_auth_state = SHELL_AUTH_SETUP_PASSWORD;
	else
		shell_auth_state = SHELL_AUTH_BLOCKED;
}

static void shell_refresh_setup_state(void)
{
	int status;

	if (shell_auth_state != SHELL_AUTH_SETUP_PASSWORD &&
	    shell_auth_state != SHELL_AUTH_SETUP_CONFIRM)
		return;
	status = io_auth_database_load();
	if (status == 0) {
		memset(auth_name, 0, sizeof(auth_name));
		memset(auth_password, 0, sizeof(auth_password));
		shell_auth_state = SHELL_AUTH_LOGIN_NAME;
		io_print("\naccount setup is ready\n");
		shell_print_prompt();
	} else if (status != -ENOENT) {
		auth_database_error = status;
		shell_auth_state = SHELL_AUTH_BLOCKED;
		io_print("\nauthentication unavailable (error %d); attach a writable ext2 volume\n",
			 status);
	}
}

void shell_run(void)
{
	u32 check_count = 0;

	shell_begin();
	(void)io_tty_set_foreground((uint32_t)io_getpid());
	for (;;) {
		char buf[64];
		long n;
		long i;

		if (++check_count >= 20) {
			check_count = 0;
			shell_refresh_setup_state();
		}
		shell_job_tick();
		if (shell_fg_pid) {
			io_sleep(5);
			continue;
		}
		n = io_console_poll(buf, sizeof(buf));
		if (n > 0) {
			for (i = 0; i < n; i++)
				shell_feed_char(buf[i]);
		} else {
			io_sleep(5);
		}
	}
}

int ironos_main(int argc, char **argv)
{
	if (argc >= 3 && !strcmp(argv[1], "-c")) {
		shell_init_noninteractive();
		(void)shell_exec_line(argv[2]);
		return shell_last_status;
	}
	if (argc >= 2 && argv[1][0] != '-') {
		shell_init_noninteractive();
		(void)shell_run_script(argv[1]);
		return shell_last_status;
	}
	shell_init();
	shell_run();
	return 0;
}
