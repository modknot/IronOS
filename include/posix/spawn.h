/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _POSIX_SPAWN_H
#define _POSIX_SPAWN_H

#ifdef __cplusplus
extern "C" {
#endif

#include <signal.h>
#include <sys/types.h>

#define POSIX_SPAWN_RESETIDS 1
#define POSIX_SPAWN_SETPGROUP 2
#define POSIX_SPAWN_SETSIGDEF 4
#define POSIX_SPAWN_SETSIGMASK 8

typedef struct {
	short flags;
	pid_t pgrp;
	sigset_t sigmask;
	sigset_t sigdefault;
} posix_spawnattr_t;

struct posix_spawn_action {
	int type;
	int fd;
	int newfd;
	int oflag;
	char path[256];
};

#define POSIX_SPAWN_ACTION_MAX 8

typedef struct {
	int count;
	struct posix_spawn_action acts[POSIX_SPAWN_ACTION_MAX];
} posix_spawn_file_actions_t;

int posix_spawn(pid_t *pid, const char *path,
		const posix_spawn_file_actions_t *file_actions,
		const posix_spawnattr_t *attrp, char *const argv[],
		char *const envp[]);
int posix_spawnp(pid_t *pid, const char *file,
		 const posix_spawn_file_actions_t *file_actions,
		 const posix_spawnattr_t *attrp, char *const argv[],
		 char *const envp[]);
int posix_spawnattr_init(posix_spawnattr_t *attr);
int posix_spawnattr_destroy(posix_spawnattr_t *attr);
int posix_spawnattr_setflags(posix_spawnattr_t *attr, short flags);
int posix_spawnattr_getflags(const posix_spawnattr_t *attr, short *flags);
int posix_spawn_file_actions_init(posix_spawn_file_actions_t *actions);
int posix_spawn_file_actions_destroy(posix_spawn_file_actions_t *actions);
int posix_spawn_file_actions_addopen(posix_spawn_file_actions_t *actions,
				     int fd, const char *path, int oflag,
				     mode_t mode);
int posix_spawn_file_actions_addclose(posix_spawn_file_actions_t *actions,
				      int fd);
int posix_spawn_file_actions_adddup2(posix_spawn_file_actions_t *actions,
				     int fd, int newfd);

#ifdef __cplusplus
}
#endif

#endif