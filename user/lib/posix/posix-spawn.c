/* SPDX-License-Identifier: GPL-2.0 */
#include "posix-internal.h"
#include <errno.h>
#include <fcntl.h>
#include <spawn.h>
#include <string.h>

int posix_spawnattr_init(posix_spawnattr_t *attr)
{
	if (!attr)
		return EINVAL;
	memset(attr, 0, sizeof(*attr));
	return 0;
}

int posix_spawnattr_destroy(posix_spawnattr_t *attr)
{
	(void)attr;
	return 0;
}

int posix_spawnattr_setflags(posix_spawnattr_t *attr, short flags)
{
	if (!attr)
		return EINVAL;
	attr->flags = flags;
	return 0;
}

int posix_spawnattr_getflags(const posix_spawnattr_t *attr, short *flags)
{
	if (!attr || !flags)
		return EINVAL;
	*flags = attr->flags;
	return 0;
}

int posix_spawn_file_actions_init(posix_spawn_file_actions_t *actions)
{
	if (!actions)
		return EINVAL;
	memset(actions, 0, sizeof(*actions));
	return 0;
}

int posix_spawn_file_actions_destroy(posix_spawn_file_actions_t *actions)
{
	if (!actions)
		return EINVAL;
	memset(actions, 0, sizeof(*actions));
	return 0;
}

int posix_spawn_file_actions_addopen(posix_spawn_file_actions_t *actions,
				     int fd, const char *path, int oflag,
				     mode_t mode)
{
	struct posix_spawn_action *act;

	(void)mode;
	if (!actions || !path || fd < 0)
		return EINVAL;
	if (actions->count >= POSIX_SPAWN_ACTION_MAX)
		return EAGAIN;
	if (strlen(path) >= sizeof(actions->acts[0].path))
		return ENAMETOOLONG;
	act = &actions->acts[actions->count++];
	memset(act, 0, sizeof(*act));
	act->type = 1;
	act->fd = fd;
	act->oflag = oflag;
	strcpy(act->path, path);
	return 0;
}

int posix_spawn_file_actions_addclose(posix_spawn_file_actions_t *actions,
				      int fd)
{
	struct posix_spawn_action *act;

	if (!actions || fd < 0)
		return EINVAL;
	if (actions->count >= POSIX_SPAWN_ACTION_MAX)
		return EAGAIN;
	act = &actions->acts[actions->count++];
	memset(act, 0, sizeof(*act));
	act->type = 2;
	act->fd = fd;
	return 0;
}

int posix_spawn_file_actions_adddup2(posix_spawn_file_actions_t *actions,
				     int fd, int newfd)
{
	struct posix_spawn_action *act;

	if (!actions || fd < 0 || newfd < 0)
		return EINVAL;
	if (actions->count >= POSIX_SPAWN_ACTION_MAX)
		return EAGAIN;
	act = &actions->acts[actions->count++];
	memset(act, 0, sizeof(*act));
	act->type = 3;
	act->fd = fd;
	act->newfd = newfd;
	return 0;
}

static int spawn_apply_actions(const posix_spawn_file_actions_t *actions,
			       struct ironos_spawn_io *io, int *redirected)
{
	int i;

	if (!actions)
		return 0;
	for (i = 0; i < actions->count; i++) {
		const struct posix_spawn_action *act = &actions->acts[i];

		if (act->type == 1) {
			if (act->fd == 0) {
				if (strlen(act->path) >= sizeof(io->in_path))
					return ENAMETOOLONG;
				strcpy(io->in_path, act->path);
				*redirected = 1;
			} else if (act->fd == 1) {
				if (strlen(act->path) >= sizeof(io->out_path))
					return ENAMETOOLONG;
				strcpy(io->out_path, act->path);
				if (act->oflag & O_APPEND)
					io->flags |= IRONOS_SPAWN_OUT_APPEND;
				*redirected = 1;
			} else {
				return EOPNOTSUPP;
			}
		} else {
			return EOPNOTSUPP;
		}
	}
	return 0;
}

int posix_spawn(pid_t *pid, const char *path,
		const posix_spawn_file_actions_t *file_actions,
		const posix_spawnattr_t *attrp, char *const argv[],
		char *const envp[])
{
	struct ironos_spawn_io io;
	int redirected = 0;
	int rc;
	long ret;

	(void)envp;
	if (!pid || !path)
		return EINVAL;
	if (attrp && attrp->flags)
		return EOPNOTSUPP;
	memset(&io, 0, sizeof(io));
	io.in_fd = -1;
	io.out_fd = -1;
	rc = spawn_apply_actions(file_actions, &io, &redirected);
	if (rc)
		return rc;
	if (redirected)
		ret = ironos_spawn_io(path, (char **)argv, &io);
	else
		ret = ironos_spawn(path, (char **)argv);
	if (ret < 0)
		return (int)(-ret);
	*pid = (pid_t)ret;
	return 0;
}

int posix_spawnp(pid_t *pid, const char *file,
		 const posix_spawn_file_actions_t *file_actions,
		 const posix_spawnattr_t *attrp, char *const argv[],
		 char *const envp[])
{
	static const char *const dirs[] = {
		"/iron/apps/", "/iron/bin/", "/bin/",
	};
	char path[512];
	size_t flen;
	int i;

	if (!pid || !file)
		return EINVAL;
	if (strchr(file, '/'))
		return posix_spawn(pid, file, file_actions, attrp, argv, envp);
	flen = strlen(file);
	for (i = 0; i < (int)(sizeof(dirs) / sizeof(dirs[0])); i++) {
		size_t dlen = strlen(dirs[i]);
		int rc;

		if (dlen + flen + 1 > sizeof(path))
			continue;
		memcpy(path, dirs[i], dlen);
		memcpy(path + dlen, file, flen + 1);
		rc = posix_spawn(pid, path, file_actions, attrp, argv, envp);
		if (!rc)
			return 0;
		if (rc != ENOENT)
			return rc;
	}
	return ENOENT;
}