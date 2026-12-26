/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Filesystem-namespace AF_UNIX rendezvous.  A listener only keeps the
 * unaccepted ends of two kernel pipes per queued connection; accepted
 * connections are handed to user space as ordinary read/write file handles.
 */
#include <kernel/types.h>
#include <kernel/errno.h>
#include <kernel/locks.h>
#include <kernel/mm.h>
#include <kernel/pipe.h>
#include <kernel/sched.h>
#include <kernel/string.h>
#include <kernel/unix.h>

#define UNIX_LISTENERS 16
#define UNIX_BACKLOG 8
#define UNIX_PATH_MAX 256
#define OPEN_READ 1
#define OPEN_WRITE 2

struct unix_pending {
	struct pipe *c2s;
	struct pipe *s2c;
};

struct unix_listener {
	int used;
	char path[UNIX_PATH_MAX];
	int count;
	struct unix_pending q[UNIX_BACKLOG];
};

static struct unix_listener listeners[UNIX_LISTENERS];

unsigned long irq_save_flags(void);
void irq_restore_flags(unsigned long flags);

static void drop_pending(struct unix_pending *p)
{
	/* Server read end of c2s and write end of s2c. */
	pipe_close(p->c2s, 0);
	pipe_close(p->s2c, 1);
}

static void destroy_unconnected(struct pipe *c2s, struct pipe *s2c)
{
	pipe_close(c2s, 0);
	pipe_close(c2s, 1);
	pipe_close(s2c, 0);
	pipe_close(s2c, 1);
}

static int alloc_file_slots(struct task *task, int slots[2])
{
	int i;
	int n = 0;

	if (!task || !task->file_table)
		return -EBADF;
	for (i = 0; i < TASK_FILE_MAX && n < 2; i++) {
		struct task_file *f = &task->file_table->files[i];

		if (!f->inode && !f->pipe)
			slots[n++] = i;
	}
	return n == 2 ? 0 : -EMFILE;
}

static void install_pipe_slot(struct task *task, int slot, struct pipe *p,
			      int write_end)
{
	struct task_file *f = &task->file_table->files[slot];

	f->inode = 0;
	f->pipe = p;
	f->pipe_write = (u8)write_end;
	f->flags = write_end ? OPEN_WRITE : OPEN_READ;
	f->pos_ref = 0;
}

long unix_listen_open(const char *path, int backlog)
{
	unsigned long flags;
	int i;
	int free_slot = -1;

	(void)backlog;
	if (!path || !path[0])
		return -EINVAL;
	if (strlen(path) >= UNIX_PATH_MAX)
		return -ENAMETOOLONG;
	flags = irq_save_flags();
	for (i = 0; i < UNIX_LISTENERS; i++) {
		struct unix_listener *l = &listeners[i];

		if (l->used && !strcmp(l->path, path)) {
			irq_restore_flags(flags);
			return -EADDRINUSE;
		}
		if (!l->used && free_slot < 0)
			free_slot = i;
	}
	if (free_slot < 0) {
		irq_restore_flags(flags);
		return -ENOSPC;
	}
	listeners[free_slot].used = 1;
	listeners[free_slot].count = 0;
	strncpy(listeners[free_slot].path, path, UNIX_PATH_MAX - 1);
	listeners[free_slot].path[UNIX_PATH_MAX - 1] = '\0';
	irq_restore_flags(flags);
	return free_slot;
}

long unix_connect(struct task *task, const char *path, int out[2])
{
	struct pipe *c2s;
	struct pipe *s2c;
	unsigned long flags;
	int slots[2];
	int found = 0;
	int i;
	long ret;

	if (!path || !path[0])
		return -EINVAL;
	if (strlen(path) >= UNIX_PATH_MAX)
		return -ENAMETOOLONG;
	ret = alloc_file_slots(task, slots);
	if (ret < 0)
		return ret;
	c2s = pipe_create();
	s2c = pipe_create();
	if (!c2s || !s2c) {
		if (c2s) {
			pipe_close(c2s, 0);
			pipe_close(c2s, 1);
		}
		if (s2c) {
			pipe_close(s2c, 0);
			pipe_close(s2c, 1);
		}
		return -ENOMEM;
	}
	flags = irq_save_flags();
	for (i = 0; i < UNIX_LISTENERS; i++) {
		struct unix_listener *l = &listeners[i];

		if (!l->used || strcmp(l->path, path))
			continue;
		if (l->count >= UNIX_BACKLOG) {
			found = -ECONNREFUSED;
			break;
		}
		l->q[l->count].c2s = c2s;
		l->q[l->count].s2c = s2c;
		l->count++;
		found = 1;
		break;
	}
	irq_restore_flags(flags);
	if (found != 1) {
		destroy_unconnected(c2s, s2c);
		return found < 0 ? found : -ENOENT;
	}
	/* Client: reads s2c, writes c2s.  Server side stays queued. */
	install_pipe_slot(task, slots[0], s2c, 0);
	install_pipe_slot(task, slots[1], c2s, 1);
	out[0] = slots[0];
	out[1] = slots[1];
	return 0;
}

long unix_accept(struct task *task, long listener, int out[2])
{
	struct unix_pending pend;
	struct unix_listener *l;
	unsigned long flags;
	int slots[2];
	long ret;

	if (listener < 0 || listener >= UNIX_LISTENERS)
		return -EBADF;
	ret = alloc_file_slots(task, slots);
	if (ret < 0)
		return ret;
	flags = irq_save_flags();
	l = &listeners[listener];
	if (!l->used) {
		irq_restore_flags(flags);
		return -EBADF;
	}
	if (!l->count) {
		irq_restore_flags(flags);
		return -EAGAIN;
	}
	pend = l->q[0];
	for (int i = 1; i < l->count; i++)
		l->q[i - 1] = l->q[i];
	l->count--;
	irq_restore_flags(flags);
	/* Server: reads c2s, writes s2c. */
	install_pipe_slot(task, slots[0], pend.c2s, 0);
	install_pipe_slot(task, slots[1], pend.s2c, 1);
	out[0] = slots[0];
	out[1] = slots[1];
	return 0;
}

long unix_listener_poll(long listener)
{
	unsigned long flags;
	long ev;

	if (listener < 0 || listener >= UNIX_LISTENERS)
		return -EBADF;
	flags = irq_save_flags();
	if (!listeners[listener].used)
		ev = -EBADF;
	else
		ev = listeners[listener].count > 0 ? 1 : 0;
	irq_restore_flags(flags);
	return ev;
}

long unix_listener_close(long listener)
{
	struct unix_pending pending[UNIX_BACKLOG];
	int count = 0;
	unsigned long flags;

	if (listener < 0 || listener >= UNIX_LISTENERS)
		return -EBADF;
	flags = irq_save_flags();
	if (!listeners[listener].used) {
		irq_restore_flags(flags);
		return -EBADF;
	}
	listeners[listener].used = 0;
	count = listeners[listener].count;
	for (int i = 0; i < count; i++)
		pending[i] = listeners[listener].q[i];
	listeners[listener].count = 0;
	irq_restore_flags(flags);
	for (int i = 0; i < count; i++)
		drop_pending(&pending[i]);
	return 0;
}