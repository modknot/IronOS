/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _POSIX_UNISTD_H
#define _POSIX_UNISTD_H

#ifdef __cplusplus
extern "C" {
#endif

#include <sys/types.h>

#define STDIN_FILENO 0
#define STDOUT_FILENO 1
#define STDERR_FILENO 2
#define SEEK_SET 0
#define SEEK_CUR 1
#define SEEK_END 2

#define F_OK 0
#define X_OK 1
#define W_OK 2
#define R_OK 4

#define _SC_ARG_MAX 0
#define _SC_CHILD_MAX 1
#define _SC_CLK_TCK 2
#define _SC_NGROUPS_MAX 3
#define _SC_OPEN_MAX 4
#define _SC_STREAM_MAX 5
#define _SC_TZNAME_MAX 6
#define _SC_JOB_CONTROL 7
#define _SC_SAVED_IDS 8
#define _SC_VERSION 29
#define _SC_PAGESIZE 30
#define _SC_PAGE_SIZE _SC_PAGESIZE
#define _SC_NPROCESSORS_CONF 83
#define _SC_NPROCESSORS_ONLN 84
#define _SC_PHYS_PAGES 85
#define _SC_AVPHYS_PAGES 86
#define _SC_THREAD_STACK_MIN 75
#define _SC_SEM_VALUE_MAX 67
#define _SC_HOST_NAME_MAX 180

#define _POSIX_VERSION 200809L
#define _POSIX_TIMERS 1
#define _POSIX_THREADS 1
#define _POSIX_MONOTONIC_CLOCK 1

ssize_t read(int fd, void *buf, size_t count);
ssize_t write(int fd, const void *buf, size_t count);
int close(int fd);
off_t lseek(int fd, off_t offset, int whence);
int fsync(int fd);
int ftruncate(int fd, off_t length);
int truncate(const char *path, off_t length);
int unlink(const char *path);
int rmdir(const char *path);
int mkdir(const char *path, mode_t mode);
int chdir(const char *path);
int fchdir(int fd);
char *getcwd(char *buf, size_t size);
int dup(int oldfd);
int dup2(int oldfd, int newfd);
int pipe(int fds[2]);
unsigned int sleep(unsigned int seconds);
int usleep(unsigned int usec);
pid_t getpid(void);
pid_t getppid(void);
int gettid(void);
uid_t getuid(void);
uid_t geteuid(void);
gid_t getgid(void);
gid_t getegid(void);
ssize_t getrandom(void *buf, size_t buflen, unsigned int flags);
int getentropy(void *buf, size_t len);
pid_t getpgid(pid_t pid);
pid_t getpgrp(void);
int setpgid(pid_t pid, pid_t pgid);
pid_t setsid(void);
pid_t getsid(pid_t pid);
extern char *optarg;
extern int optind, opterr, optopt;
int getopt(int argc, char *const argv[], const char *optstring);
int getpagesize(void);
long sysconf(int name);
int isatty(int fd);
int access(const char *path, int mode);
int chown(const char *path, uid_t owner, gid_t group);
char *realpath(const char *path, char *resolved);
void _exit(int status) __attribute__((noreturn));
void exit(int status) __attribute__((noreturn));
ssize_t readlink(const char *path, char *buf, size_t size);
int link(const char *oldpath, const char *newpath);
int symlink(const char *target, const char *linkpath);
int unlinkat(int dirfd, const char *path, int flags);
int faccessat(int dirfd, const char *path, int mode, int flags);
long pathconf(const char *path, int name);
long fpathconf(int fd, int name);

#define _PC_LINK_MAX 0
#define _PC_MAX_CANON 1
#define _PC_MAX_INPUT 2
#define _PC_NAME_MAX 3
#define _PC_PATH_MAX 4
#define _PC_PIPE_BUF 5
#define _PC_CHOWN_RESTRICTED 6
#define _PC_NO_TRUNC 7
#define _PC_VDISABLE 8

#ifdef __cplusplus
}
#endif

#endif
