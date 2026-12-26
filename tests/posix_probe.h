/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _POSIX_PROBE_H
#define _POSIX_PROBE_H
#include <ironos/start.h>
#include <ironos/native.h>

#include <arpa/inet.h>
#include <dirent.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <langinfo.h>
#include <locale.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <pthread.h>
#include <sched.h>
#include <semaphore.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/auxv.h>
#include <sys/epoll.h>
#include <sys/eventfd.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <sys/statfs.h>
#include <sys/statvfs.h>
#include <sys/file.h>
#include <ucontext.h>
#include <math.h>
#include <termios.h>
#include <sys/ioctl.h>
#include <pwd.h>
#include <grp.h>
#include <getopt.h>
#include <setjmp.h>
#include <fnmatch.h>
#include <glob.h>
#include <regex.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/timerfd.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/utsname.h>
#include <sys/wait.h>
#include <sys/uio.h>
#include <time.h>
#include <unistd.h>
#include <wchar.h>
#include <wctype.h>
#include <uchar.h>

#define PROBE_DIR "/iron/work/posix"
#define FILE_DIR PROBE_DIR "/data.txt"
#define SUB_DIR PROBE_DIR "/sub"


void put_text(const char *text);
void put_long(long value);
void fail(int code, const char *where);

#define CHECK(cond, code, where) do { if (!(cond)) fail(code, where); } while (0)

void test_uname_errno(void);
void test_files(void);
void test_pipe_dirs(void);
void test_sockets(void);
void test_dir_path(void);
void test_memory(void);
void test_time(void);
void test_env_time_locale(void);
void test_threads(void);
void test_stdlib_ext(void);
void test_printf_stdio(void);
void test_float_printf(void);
void test_termios_passwd_getopt(void);
void test_setjmp_glob(void);
void test_regex(void);
void test_statfs_locks(void);
void test_math(void);
void test_ucontext(void);
void test_epoll_eventfd(void);
void test_misc_compat(void);
void test_dirfd_at(void);
void test_timerfd(void);
void test_clock_nanosleep(void);
void test_tls_main(void);
void test_udp_socket(void);
void test_sigsetjmp(void);
void test_wchar(void);
void test_dlopen(void);
void test_signals(void);
void test_posix_spawn(void);
void test_lock_query(void);
void test_auxv_phdr(void);
void test_madvise(void);
void test_extra_compat(void);
void test_unix_socketpair(void);
void test_procfs(void);
void test_proc_exe(void);
void test_mmap_extra(void);
void test_affinity(void);
void test_unix_path(void);
void test_affinity_set(void);
void test_symlink_path(void);
void test_wait(void);

extern volatile int sig1_hits;
extern volatile int sig2_hits;
extern volatile int siginfo_hits;
extern volatile int siginfo_signo;
extern volatile uintptr_t siginfo_sp;
extern volatile uintptr_t siginfo_uc;
extern volatile uintptr_t siginfo_alt_base;
extern volatile uintptr_t siginfo_alt_size;
void on_sig1(int sig);
void on_sig2(int sig);
void on_siginfo(int sig, void *info, void *uc);
int posix_host_symbol(void);
extern ucontext_t uc_main;
extern ucontext_t uc_child;
extern volatile int uc_arg_value;
void uc_child_entry(int a, int b);

#endif
