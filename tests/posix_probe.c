/* SPDX-License-Identifier: GPL-2.0 */
#include "posix_probe.h"

__attribute__((noreturn)) void _start(struct ironos_start *start)
{
	ironos_program_base = start ? start->base : 0;
	if (start->argc > 1 && strcmp(start->argv[1], "child") == 0)
		ironos_exit_code(42);
	if (start->argc > 1 && strcmp(start->argv[1], "lockchild") == 0) {
		struct flock lk;
		int lfd = open(FILE_DIR, O_RDWR | O_CREAT, 0644);

		if (lfd < 0)
			ironos_exit_code(1);
		memset(&lk, 0, sizeof(lk));
		lk.l_type = F_WRLCK;
		lk.l_whence = SEEK_SET;
		if (fcntl(lfd, F_SETLK, &lk) != 0)
			ironos_exit_code(2);
		{
			struct timespec ts = { 1, 200000000 };

			nanosleep(&ts, 0);
		}
		ironos_exit_code(43);
	}
	if (mkdir(PROBE_DIR, 0755) != 0 && errno != EEXIST)
		fail(1, "mkdir probe dir");
	test_uname_errno();
	test_files();
	test_pipe_dirs();
	test_sockets();
	test_dir_path();
	test_memory();
	test_time();
	test_env_time_locale();
	test_threads();
	test_stdlib_ext();
	test_printf_stdio();
	test_float_printf();
	test_misc_compat();
	test_epoll_eventfd();
	test_ucontext();
	test_math();
	test_statfs_locks();
	test_termios_passwd_getopt();
	test_setjmp_glob();
	test_regex();
	test_wchar();
	test_sigsetjmp();
	test_udp_socket();
	test_dirfd_at();
	test_tls_main();
	test_clock_nanosleep();
	test_timerfd();
	test_dlopen();
	test_signals();
	test_wait();
	test_posix_spawn();
	test_lock_query();
	test_auxv_phdr();
	test_madvise();
	test_extra_compat();
	test_unix_socketpair();
	test_procfs();
	test_proc_exe();
	test_mmap_extra();
	test_affinity();
	test_unix_path();
	test_affinity_set();
	test_symlink_path();
	put_text("posix_probe: PASS\n");
	ironos_exit_code(0);
}
