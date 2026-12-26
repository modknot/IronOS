/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _SYSCALL_PROBE_H
#define _SYSCALL_PROBE_H

#include <ironos/start.h>
#include <ironos/native.h>
#include <ironos/signal.h>

#define PROBE_DIR "/iron/work/sysprobe"
#define PROBE_FILE PROBE_DIR "/data.txt"

struct thread_shared {
	volatile int state;
	volatile unsigned long seen_tls;
};

void put_text(const char *text);
void put_number(long value);
__attribute__((noreturn)) void fail(int step);
int texts_equal(const char *left, const char *right);

extern volatile int sig_seen;
extern volatile int sig_arg;
extern struct thread_shared thread_test;
void thread_worker(void *arg);
extern volatile int group_tid_ok;
void group_thread(void *arg);
void on_sig(int sig);
extern char *alt_mem;
extern volatile int alt_seen;
extern volatile int alt_onstack;
void on_alt_sig(int sig, void *info, void *uc);
void on_segv_quit(int sig);
void segv_resume(void);
void on_segv_info(int sig, void *vinfo, void *vuc);
void touch_unmapped(void);

#define REQUIRE(cond, step) do { if (!(cond)) fail(step); } while (0)

#endif
