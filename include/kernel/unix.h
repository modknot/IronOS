/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_UNIX_H
#define _IRONOS_UNIX_H

#include <kernel/types.h>

struct task;

long unix_listen_open(const char *path, int backlog);
long unix_connect(struct task *task, const char *path, int out[2]);
long unix_accept(struct task *task, long listener, int out[2]);
long unix_listener_poll(long listener);
long unix_listener_close(long listener);

#endif /* _IRONOS_UNIX_H */