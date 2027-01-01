/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_SCHED_H
#define _IRONOS_SCHED_H

#include <kernel/fs.h>
#include <kernel/types.h>
#include <kernel/security.h>

#define TASK_NAME_LEN 16
#define TASK_SLICE_TICKS 10
#define TASK_FLAG_USER 1
#define TASK_FLAG_WAITABLE 2
#define TASK_FLAG_SIGNALED 4
#define TASK_FLAG_THREAD 8
#define TASK_PARENT_NONE 0xffffffffu
#define TASK_FILE_MAX 16
#define TASK_SIG_MAX 31
#define TASK_SIG_DEPTH 4
#define TASK_SIG_FRAME_WORDS 22
#define TASK_FPU_BYTES 512

struct task_fpu {
	u8 data[TASK_FPU_BYTES] __attribute__((aligned(16)));
};

struct task_stdio {
	struct pipe *stdin_pipe;
	struct pipe *stdout_pipe;
	struct inode *in_inode;
	u64 in_pos;
	struct inode *out_inode;
	u64 out_pos;
};

struct inode;
struct pipe;

struct task_file_pos {
	u32 refs;
	u32 pad;
	u64 pos;
};

struct task_file {
	struct inode *inode;
	struct pipe *pipe;
	u8 pipe_write;
	u32 flags;
	struct task_file_pos *pos_ref;
};

void task_file_pos_put(struct task_file_pos *pos);

struct task_files {
	u32 refs;
	struct task_file files[TASK_FILE_MAX];
};

enum task_state {
	TASK_RUNNING = 0,
	TASK_READY,
	TASK_SLEEPING,
	TASK_DEAD,
};

struct task_signal {
	u32 refs;
	u32 flags[TASK_SIG_MAX + 1];
	u64 handler[TASK_SIG_MAX + 1];
	u64 restorer[TASK_SIG_MAX + 1];
};

struct task {
	u32 pid;
	u32 tgid;		/* thread-group id, shared by threads */
	u32 state;
	u32 flags;
	u32 cpu;		/* owning CPU runqueue */
	u32 affinity_pad;
	u64 cpu_affinity;	/* allowed CPU bitmask, 0 means all online */
	u32 ticks;		/* remaining slice, in timer ticks */
	u16 umask;
	u32 parent_pid;
	u32 exit_code;
	u64 sleep_until;	/* jiffies deadline when sleeping */
	s32 nice;		/* -20..19, default 0 */
	u64 vruntime;		/* weighted virtual runtime */
	u64 cpu_ticks;		/* timer ticks spent running */
	u64 start_ms;		/* jiffies when the task was created */
	u64 kernel_rsp;		/* saved kernel stack pointer */
	u64 stack_base;		/* allocated stack base, 0 for the boot task */
	u64 kstack_top;		/* TSS.rsp0 while this task runs in ring 3 */
	u64 cr3;		/* user page table, 0 for a kernel task */
	u64 user_entry;
	u64 user_stack;
	u64 user_arg;
	u64 user_code_phys;
	u64 user_stack_phys;
	void *user_data;
	void (*fn)(void);	/* kernel thread entry point */
	void (*release)(struct task *);
	char name[TASK_NAME_LEN];
	struct security_cred cred;
	struct task *next;	/* ready queue link */
	struct task *sleep_next;	/* sorted sleep queue link */
	struct task *all_next;	/* global task list link */
	u8 sleep_queued;
	u8 wait_input;		/* blocked in SYS_INPUT_WAIT */
	int stack_slot;		/* static kernel stack pool slot, -1 for the boot task */
	char *io_buf;		/* per-task syscall I/O buffer */
	struct task_stdio stdio;
	char cwd[PATH_MAX];
	struct task_files *file_table;
	struct task_signal *sig;
	u64 sig_frame[TASK_SIG_DEPTH][TASK_SIG_FRAME_WORDS];
	u8 sig_user_frame[TASK_SIG_DEPTH];
	u8 sig_on_alt[TASK_SIG_DEPTH];
	u8 sig_pad[3];
	u32 sig_pending;
	u32 sig_blocked;
	u32 sig_alt_flags;
	u32 sig_depth;
	u32 sig_fault_code;
	u32 sig_saved_mask[TASK_SIG_DEPTH];
	u64 sig_alt_sp;
	u64 sig_alt_size;
	u64 sig_fault_addr;
	u64 futex_key;
	u8 futex_waiting;
	u8 futex_pad[7];
	u64 fs_base;
	struct task_fpu fpu;
};

struct pt_regs;

void sched_early_init(void);
void sched_init(void);
struct task *task_create(void (*fn)(void), const char *name);
struct task *task_create_user(u64 cr3, u64 entry, u64 stack, u64 user_arg,
			      u64 code_phys, u64 stack_phys,
			      void *user_data,
			      const struct security_cred *cred,
			      const struct task_stdio *stdio,
			      void (*release)(struct task *),
			      const char *name, u32 parent_pid);
struct task *task_create_thread(u64 entry, u64 stack, u64 arg, u64 fs_base,
				void *user_data,
				void (*release)(struct task *));
void schedule(void);
void task_yield(void);
void task_sleep_ms(u32 ms);
void task_wait_input(u64 deadline);
void sched_wake_input(void);
int task_set_nice(u32 pid, int nice);
void task_exit(void);
void task_exit_code(u32 code);
void task_exit_group(u32 code) __attribute__((noreturn));
void task_exit_code_futex(u32 code, u64 futex_key) __attribute__((noreturn));
long task_wait_child(u32 pid, u32 *code);
long task_try_wait_child(u32 pid, u32 *code);
int task_signal(u32 pid, u32 sig);
int task_signal_tgid(u32 tgid, u32 sig);
int task_sigaction(struct task *t, u32 sig, u64 handler, u64 restorer);
int task_rt_sigaction(struct task *t, u32 sig, u64 handler, u64 restorer,
		      u32 flags);
int task_sigreturn(struct task *t, struct pt_regs *regs);
void task_deliver_signal(struct pt_regs *regs);
int task_raise_signal(struct pt_regs *regs, u32 sig, u64 fault_addr,
		      u32 fault_code);
int task_has_signal_handler(struct task *t, u32 sig);
long task_futex_wait(u64 key, u32 expected, u64 timeout_ms);
long task_futex_wake(u64 key, u32 count);
long task_get_affinity(u32 pid, u64 *mask);
long task_set_affinity(u32 pid, u64 mask);
long task_set_fs_base(u64 base);
u64 task_get_fs_base(void);

struct task *task_current(void);
struct task *task_first(void);
struct task *task_next(struct task *t);

void sched_tick(void);
int sched_needs_resched(void);

void sched_demo_start(void);
void sched_prepare_ap_cpu(u32 cpu);
void sched_enter_ap_cpu(u32 cpu) __attribute__((noreturn));

#endif /* _IRONOS_SCHED_H */
