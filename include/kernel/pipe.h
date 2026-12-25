/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_PIPE_H
#define _IRONOS_PIPE_H

#include <kernel/types.h>

struct task;
struct pipe;

struct pipe *pipe_create(void);
void pipe_close(struct pipe *p, int write_end);
void pipe_dup(struct pipe *p, int write_end);
long pipe_read(struct pipe *p, void *buf, u32 len);
long pipe_write(struct pipe *p, const void *buf, u32 len);
long pipe_poll(struct pipe *p);
void task_files_close(struct task *t);

#endif /* _IRONOS_PIPE_H */