/* SPDX-License-Identifier: GPL-2.0 */
#include <kernel/types.h>
#include <kernel/errno.h>
#include <kernel/mm.h>
#include <kernel/pipe.h>
#include <kernel/locks.h>
#include <kernel/sched.h>
#include <kernel/string.h>

unsigned long irq_save_flags(void);
void irq_restore_flags(unsigned long flags);

#define PIPE_CAPACITY 1024

struct pipe {
	u8 *ring;
	u32 capacity;
	u32 read_pos;
	u32 write_pos;
	u32 count;
	u32 readers;
	u32 writers;
};

unsigned long irq_save_flags(void);
void irq_restore_flags(unsigned long flags);

struct pipe *pipe_create(void)
{
	struct pipe *p = kzalloc(sizeof(*p));

	if (!p)
		return 0;
	p->ring = kmalloc(PIPE_CAPACITY);
	if (!p->ring) {
		kfree(p);
		return 0;
	}
	p->capacity = PIPE_CAPACITY;
	p->readers = 1;
	p->writers = 1;
	return p;
}

static void pipe_maybe_free(struct pipe *p)
{
	if (p->readers || p->writers)
		return;
	kfree(p->ring);
	p->ring = 0;
	kfree(p);
}

void pipe_close(struct pipe *p, int write_end)
{
	unsigned long flags;

	if (!p)
		return;
	flags = irq_save_flags();
	if (write_end) {
		if (p->writers)
			p->writers--;
	} else {
		if (p->readers)
			p->readers--;
	}
	irq_restore_flags(flags);
	pipe_maybe_free(p);
}

void pipe_dup(struct pipe *p, int write_end)
{
	unsigned long flags;

	if (!p)
		return;
	flags = irq_save_flags();
	if (write_end)
		p->writers++;
	else
		p->readers++;
	irq_restore_flags(flags);
}

void task_files_close(struct task *t)
{
	int i;

	if (!t || !t->file_table)
		return;
	if (--t->file_table->refs)
		return;
	vfs_lock_release_owner(t->tgid);
	for (i = 0; i < TASK_FILE_MAX; i++) {
		struct task_file *f = &t->file_table->files[i];

		if (f->pipe) {
			pipe_close(f->pipe, f->pipe_write);
			f->pipe = 0;
			f->pipe_write = 0;
		}
		if (f->pos_ref) {
			task_file_pos_put(f->pos_ref);
			f->pos_ref = 0;
		}
		f->inode = 0;
		f->flags = 0;
	}
	if (t->stdio.stdin_pipe) {
		pipe_close(t->stdio.stdin_pipe, 0);
		t->stdio.stdin_pipe = 0;
	}
	if (t->stdio.stdout_pipe) {
		pipe_close(t->stdio.stdout_pipe, 1);
		t->stdio.stdout_pipe = 0;
	}
	t->stdio.in_inode = 0;
	t->stdio.in_pos = 0;
	t->stdio.out_inode = 0;
	t->stdio.out_pos = 0;
	kfree(t->file_table);
	t->file_table = 0;
}

long pipe_read(struct pipe *p, void *buf, u32 len)
{
	u8 *out = buf;

	if (!p || !out)
		return -EINVAL;
	if (!len)
		return 0;

	for (;;) {
		unsigned long flags = irq_save_flags();
		u32 n;
		u32 i;

		if (p->count) {
			n = len < p->count ? len : p->count;
			for (i = 0; i < n; i++) {
				out[i] = p->ring[p->read_pos];
				p->read_pos = (p->read_pos + 1) % p->capacity;
			}
			p->count -= n;
			irq_restore_flags(flags);
			return (long)n;
		}
		if (!p->writers) {
			irq_restore_flags(flags);
			return 0;
		}
		if (task_current() &&
		    (task_current()->flags & TASK_FLAG_SIGNALED)) {
			irq_restore_flags(flags);
			return -EINTR;
		}
		irq_restore_flags(flags);
		task_sleep_ms(2);
	}
}

long pipe_write(struct pipe *p, const void *buf, u32 len)
{
	const u8 *in = buf;

	if (!p || !in)
		return -EINVAL;
	if (!len)
		return 0;

	for (;;) {
		unsigned long flags = irq_save_flags();
		u32 space;
		u32 n;
		u32 i;

		if (!p->readers) {
			irq_restore_flags(flags);
			return -EPIPE;
		}
		space = p->capacity - p->count;
		if (space) {
			n = len < space ? len : space;
			for (i = 0; i < n; i++) {
				p->ring[p->write_pos] = in[i];
				p->write_pos = (p->write_pos + 1) % p->capacity;
			}
			p->count += n;
			irq_restore_flags(flags);
			return (long)n;
		}
		if (task_current() &&
		    (task_current()->flags & TASK_FLAG_SIGNALED)) {
			irq_restore_flags(flags);
			return -EINTR;
		}
		irq_restore_flags(flags);
		task_sleep_ms(2);
	}
}
long pipe_poll(struct pipe *p)
{
	unsigned long flags;
	long ev = 0;

	if (!p)
		return 0;
	flags = irq_save_flags();
	if (p->count > 0 || !p->writers)
		ev |= 1;
	if (p->count < p->capacity || !p->readers)
		ev |= 2;
	if (!p->writers)
		ev |= 4;
	irq_restore_flags(flags);
	return ev;
}
