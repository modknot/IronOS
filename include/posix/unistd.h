/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _POSIX_UNISTD_H
#define _POSIX_UNISTD_H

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

#define _SC_PAGESIZE 30
#define _SC_PAGE_SIZE _SC_PAGESIZE
#define _SC_NPROCESSORS_ONLN 84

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
char *getcwd(char *buf, size_t size);
int dup(int oldfd);
int dup2(int oldfd, int newfd);
int pipe(int fds[2]);
unsigned int sleep(unsigned int seconds);
int usleep(unsigned int usec);
pid_t getpid(void);
pid_t getppid(void);
int gettid(void);
int getpagesize(void);
long sysconf(int name);
int isatty(int fd);
int access(const char *path, int mode);
int chown(const char *path, uid_t owner, gid_t group);
char *realpath(const char *path, char *resolved);
void _exit(int status) __attribute__((noreturn));
void exit(int status) __attribute__((noreturn));
ssize_t readlink(const char *path, char *buf, size_t size);

#endif
