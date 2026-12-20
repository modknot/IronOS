/* SPDX-License-Identifier: GPL-2.0 */

#include <asm/io.h>
#include <kernel/mm.h>
#include <kernel/pipe.h>
#include <kernel/printk.h>
#include <kernel/sched.h>
#include <kernel/security.h>
#include <kernel/string.h>
#include <kernel/timer.h>

#define STACK_SIZE 65536
#define TASK_STACKS 8
#define TASK_IO_MAX 4096

static u8 task_stack_pool[TASK_STACKS][STACK_SIZE]
	__attribute__((aligned(16)));
static char task_io_buf[TASK_STACKS][TASK_IO_MAX];
static struct task task_pool[TASK_STACKS];
static u8 task_slot_used[TASK_STACKS];

void switch_to(u64 *save_rsp, u64 new_rsp);
unsigned long irq_save_flags(void);
void irq_restore_flags(unsigned long flags);
void tss_set_rsp0(u64 rsp0);
u64 kernel_pagetable_cr3(void);
void user_enter_task(u64 cr3, u64 entry, u64 stack, u64 arg)
	__attribute__((sysv_abi));

extern u64 kernel_cr3_save;

u64 sched_current_cr3;

static struct task main_task;
static struct task *current = &main_task;

static u64 sched_read_cr3(void)
{
	u64 cr3;

	__asm__ volatile("mov %%cr3, %0" : "=r"(cr3));
	return cr3;
}
static struct task *ready_head;
static struct task *all_head;
static struct task *sleep_head;
static u64 min_vruntime;
static u32 next_pid = 1;
static volatile int need_resched;

static void enqueue(struct task *t);
static void sleep_queue_remove(struct task *t);
static void task_wake(struct task *t);

static unsigned long irq_save(void)
{
	return irq_save_flags();
}

static void irq_restore(unsigned long flags)
{
	irq_restore_flags(flags);
}

static u32 nice_charge(int nice)
{
	if (nice <= -10)
		return 1;
	if (nice <= -5)
		return 2;
	if (nice <= 0)
		return 4;
	if (nice <= 10)
		return 8;
	return 16;
}

static void place_entity(struct task *t)
{
	if (t->vruntime < min_vruntime)
		t->vruntime = min_vruntime;
}

static void enqueue(struct task *t)
{
	struct task *prev = 0;
	struct task *cur = ready_head;

	t->next = 0;
	while (cur && cur->vruntime <= t->vruntime) {
		prev = cur;
		cur = cur->next;
	}
	if (prev)
		prev->next = t;
	else
		ready_head = t;
	t->next = cur;
}

static struct task *dequeue(void)
{
	struct task *t = ready_head;

	if (!t)
		return 0;
	ready_head = t->next;
	t->next = 0;
	if (t->vruntime > min_vruntime)
		min_vruntime = t->vruntime;
	return t;
}

static void sleep_queue_add(struct task *t)
{
	struct task **link = &sleep_head;

	if (t->sleep_queued)
		sleep_queue_remove(t);
	while (*link && (*link)->sleep_until <= t->sleep_until)
		link = &(*link)->sleep_next;
	t->sleep_next = *link;
	*link = t;
	t->sleep_queued = 1;
}

static void sleep_queue_remove(struct task *t)
{
	struct task **link = &sleep_head;

	while (*link) {
		if (*link == t) {
			*link = t->sleep_next;
			t->sleep_next = 0;
			t->sleep_queued = 0;
			return;
		}
		link = &(*link)->sleep_next;
	}
	t->sleep_queued = 0;
	t->sleep_next = 0;
}

static void task_wake(struct task *t)
{
	if (t->state != TASK_SLEEPING)
		return;
	if (t->sleep_queued)
		sleep_queue_remove(t);
	t->sleep_until = 0;
	t->wait_input = 0;
	t->state = TASK_READY;
	place_entity(t);
	enqueue(t);
	need_resched = 1;
}

static int wake_sleepers(void)
{
	u64 now = get_jiffies();
	int woken = 0;

	while (sleep_head && sleep_head->sleep_until &&
	       now >= sleep_head->sleep_until) {
		struct task *t = sleep_head;

		sleep_queue_remove(t);
		t->state = TASK_READY;
		t->sleep_until = 0;
		place_entity(t);
		enqueue(t);
		woken = 1;
	}
	return woken;
}

static void task_start(void) __attribute__((noinline));

static void task_start(void)
{
	struct task *t = current;

	if (t->flags & TASK_FLAG_USER) {
		/* switch_to leaves IF clear; iretq sets it from the frame. */
		tss_set_rsp0(t->kstack_top);
		user_enter_task(t->cr3, t->user_entry, t->user_stack,
				t->user_arg);
		task_exit();
	}

	sti();
	t->fn();
	task_exit();
}

static struct task *task_alloc(const char *name)
{
	struct task *t = 0;
	u64 stack;
	u64 *sp;
	unsigned long flags;
	int i;

	flags = irq_save();

	for (i = 0; i < TASK_STACKS; i++) {
		if (!task_slot_used[i]) {
			task_slot_used[i] = 1;
			t = &task_pool[i];
			break;
		}
	}
	if (i == TASK_STACKS) {
		irq_restore(flags);
		printk("sched: no free task slot\n");
		return 0;
	}

	memset(t, 0, sizeof(*t));
	t->stack_slot = i;
	t->ctx_cr3 = kernel_cr3_save ? kernel_cr3_save :
		     kernel_pagetable_cr3();
	t->io_buf = task_io_buf[i];
	stack = (u64)(uintptr_t)task_stack_pool[i];

	t->pid = next_pid++;
	t->state = TASK_READY;
	t->ticks = TASK_SLICE_TICKS;
	t->vruntime = min_vruntime;
	t->umask = current ? current->umask : 0022;
	t->parent_pid = TASK_PARENT_NONE;
	t->stack_base = stack;
	t->kstack_top = stack + STACK_SIZE;
	if (current) {
		t->cred = current->cred;
		strcpy(t->cwd, current->cwd);
	} else {
		strcpy(t->cwd, "/");
	}

	if (name) {
		strncpy(t->name, name, TASK_NAME_LEN - 1);
		t->name[TASK_NAME_LEN - 1] = '\0';
	}

	/*
	 * The fabricated frame is popped by switch_to: r15, r14, r13, r12,
	 * rbx, rbp, then the return address. One extra slot at the top stands
	 * in for the absent return address so task_start sees rsp = 8 mod 16.
	 */
	sp = (u64 *)(uintptr_t)(stack + STACK_SIZE);
	sp -= 8;
	sp[0] = 0;
	sp[1] = 0;
	sp[2] = 0;
	sp[3] = 0;
	sp[4] = 0;
	sp[5] = 0;
	sp[6] = (u64)(uintptr_t)task_start;
	t->kernel_rsp = (u64)(uintptr_t)sp;

	irq_restore(flags);
	return t;
}

static void task_link(struct task *t)
{
	t->all_next = 0;
	if (!all_head) {
		all_head = t;
	} else {
		struct task *p = all_head;

		while (p->all_next)
			p = p->all_next;
		p->all_next = t;
	}
	enqueue(t);
}

static void task_reap(struct task *keep)
{
	struct task *prev = 0;
	struct task *t = all_head;

	while (t) {
		struct task *next = t->all_next;

		if (t != keep && t->state == TASK_DEAD &&
		    !(t->flags & TASK_FLAG_WAITABLE)) {
			if (prev)
				prev->all_next = next;
			else
				all_head = next;
			if (t->release)
				t->release(t);
			if (t->stack_slot >= 0 && t->stack_slot < TASK_STACKS)
				task_slot_used[t->stack_slot] = 0;
		} else {
			prev = t;
		}
		t = next;
	}
}

void sched_init(void)
{
	memset(task_slot_used, 0, sizeof(task_slot_used));
	memset(&main_task, 0, sizeof(main_task));

	main_task.pid = 0;
	main_task.parent_pid = TASK_PARENT_NONE;
	main_task.cwd[0] = '/';
	main_task.cwd[1] = '\0';
	main_task.state = TASK_RUNNING;
	main_task.ticks = TASK_SLICE_TICKS;
	main_task.umask = 0022;
	main_task.fn = 0;
	main_task.stack_base = 0;
	main_task.stack_slot = -1;
	main_task.kernel_rsp = 0;
	main_task.all_next = 0;
	main_task.cred.uid = 0;
	main_task.cred.gid = 0;
	main_task.cred.caps = CAP_DAC_OVERRIDE | CAP_CHOWN | CAP_SETUID |
			      CAP_MAC_ADMIN | CAP_FOWNER;
	strncpy(main_task.cred.domain, "sysadm_t",
		sizeof(main_task.cred.domain) - 1);
	strncpy(main_task.name, "main", TASK_NAME_LEN - 1);
	main_task.name[TASK_NAME_LEN - 1] = '\0';

	all_head = &main_task;
	current = &main_task;
	kernel_cr3_save = kernel_pagetable_cr3();
	main_task.ctx_cr3 = kernel_cr3_save;
	sched_current_cr3 = 0;

	printk("sched: round-robin scheduler up (%u ms slice)\n",
	       TASK_SLICE_TICKS);
}

struct task *task_create(void (*fn)(void), const char *name)
{
	struct task *t = task_alloc(name);

	if (!t)
		return 0;

	t->fn = fn;
	task_link(t);
	return t;
}

struct task *task_create_user(u64 cr3, u64 entry, u64 stack, u64 user_arg,
			      u64 code_phys, u64 stack_phys,
			      void *user_data,
			      const struct security_cred *cred,
			      void (*release)(struct task *),
			      const char *name, u32 parent_pid)
{
	struct task *t = task_alloc(name);

	if (!t)
		return 0;

	t->flags = TASK_FLAG_USER;
	if (parent_pid != TASK_PARENT_NONE) {
		t->parent_pid = parent_pid;
		t->flags |= TASK_FLAG_WAITABLE;
	}
	if (cred) {
		t->cred = *cred;
	} else {
		t->cred.uid = 65534;
		t->cred.gid = 65534;
		t->cred.group_count = 0;
		t->cred.caps = 0;
		t->umask = 0077;
		memset(t->cred.groups, 0, sizeof(t->cred.groups));
		memset(t->cred.domain, 0, sizeof(t->cred.domain));
		strncpy(t->cred.domain, "user_t", sizeof(t->cred.domain) - 1);
	}
	t->cr3 = cr3;
	t->user_entry = entry;
	t->user_stack = stack;
	t->user_arg = user_arg;
	t->user_code_phys = code_phys;
	t->user_stack_phys = stack_phys;
	t->user_data = user_data;
	t->release = release;
	task_link(t);
	return t;
}

static void orphan_children(u32 pid)
{
	struct task *t;

	for (t = all_head; t; t = t->all_next) {
		if (t->parent_pid == pid && (t->flags & TASK_FLAG_WAITABLE)) {
			t->flags &= ~TASK_FLAG_WAITABLE;
			t->parent_pid = TASK_PARENT_NONE;
		}
	}
}

static void mark_dead(struct task *t, u32 code)
{
	orphan_children(t->pid);
	task_files_close(t);
	t->exit_code = code;
	t->state = TASK_DEAD;
}

static int take_dead_child(u32 pid, u32 *code)
{
	struct task *t;

	for (t = all_head; t; t = t->all_next) {
		if (t->parent_pid != current->pid ||
		    !(t->flags & TASK_FLAG_WAITABLE))
			continue;
		if (pid != 0 && pid != 0xffffffffu && t->pid != pid)
			continue;
		if (t->state == TASK_DEAD) {
			u32 child_pid = t->pid;

			if (code)
				*code = t->exit_code;
			t->flags &= ~TASK_FLAG_WAITABLE;
			t->parent_pid = TASK_PARENT_NONE;
			return (int)child_pid;
		}
	}
	return 0;
}

static int has_child(u32 pid)
{
	struct task *t;

	for (t = all_head; t; t = t->all_next) {
		if (t->parent_pid == current->pid &&
		    (t->flags & TASK_FLAG_WAITABLE) &&
		    (pid == 0 || pid == 0xffffffffu || t->pid == pid))
			return 1;
	}
	return 0;
}

void schedule(void)
{
	struct task *prev = current;
	struct task *next;
	unsigned long flags;

	flags = irq_save();
	task_reap(prev);

	if (prev->state == TASK_RUNNING &&
	    (prev->flags & TASK_FLAG_SIGNALED))
		mark_dead(prev, prev->exit_code);

	next = dequeue();
	while (next && (next->flags & TASK_FLAG_SIGNALED)) {
		mark_dead(next, next->exit_code);
		next = dequeue();
	}
	if (!next) {
		/* Nothing runnable: keep the current task on the CPU. */
		if (prev->state == TASK_RUNNING)
			prev->ticks = TASK_SLICE_TICKS;
		need_resched = 0;
		irq_restore(flags);
		return;
	}

	if (prev->state == TASK_RUNNING) {
		prev->state = TASK_READY;
		enqueue(prev);
	}

	next->state = TASK_RUNNING;
	next->ticks = TASK_SLICE_TICKS;
	prev->ctx_cr3 = sched_read_cr3();
	current = next;
	sched_current_cr3 = next->cr3;
	need_resched = 0;

	if (next->flags & TASK_FLAG_USER)
		tss_set_rsp0(next->kstack_top);
	if (next->ctx_cr3)
		write_cr3(next->ctx_cr3);

	switch_to(&prev->kernel_rsp, next->kernel_rsp);

	irq_restore(flags);
}

void task_yield(void)
{
	schedule();
}

void task_sleep_ms(u32 ms)
{
	unsigned long flags;

	if (!ms) {
		task_yield();
		return;
	}
	flags = irq_save();
	current->sleep_until = get_jiffies() + ms;
	current->state = TASK_SLEEPING;
	sleep_queue_add(current);
	schedule();

	while (current->state == TASK_SLEEPING) {
		irq_restore(flags);
		/* sti; hlt is atomic with respect to a pending tick. */
		__asm__ __volatile__("sti; hlt; cli" ::: "memory");
	}

	if (current->sleep_queued)
		sleep_queue_remove(current);
	current->sleep_until = 0;
	irq_restore(flags);
}

void task_wait_input(u64 deadline)
{
	unsigned long flags;

	flags = irq_save();
	current->wait_input = 1;
	current->sleep_until = deadline;
	current->state = TASK_SLEEPING;
	if (deadline)
		sleep_queue_add(current);
	schedule();

	while (current->state == TASK_SLEEPING) {
		irq_restore(flags);
		__asm__ __volatile__("sti; hlt; cli" ::: "memory");
	}
	if (current->sleep_queued)
		sleep_queue_remove(current);
	current->sleep_until = 0;
	current->wait_input = 0;
	irq_restore(flags);
}

void sched_wake_input(void)
{
	unsigned long flags;
	struct task *t;

	flags = irq_save();
	for (t = all_head; t; t = t->all_next) {
		if (t->wait_input && t->state == TASK_SLEEPING)
			task_wake(t);
	}
	irq_restore(flags);
}

int task_set_nice(u32 pid, int nice)
{
	unsigned long flags;
	struct task *t;

	if (nice < -20 || nice > 19)
		return -22;
	flags = irq_save();
	for (t = all_head; t; t = t->all_next) {
		if (t->pid == pid) {
			t->nice = nice;
			irq_restore(flags);
			return 0;
		}
	}
	irq_restore(flags);
	return -3;
}

void task_exit(void)
{
	task_exit_code(0);
}

void task_exit_code(u32 code)
{
	unsigned long flags;
	struct task *t;

	flags = irq_save();
	mark_dead(current, code);
	schedule();
	irq_restore(flags);

	/* A dead task is never picked again; park it if it somehow returns. */
	for (;;)
		__asm__ __volatile__("sti; hlt; cli" ::: "memory");
}

long task_wait_child(u32 pid, u32 *code)
{
	for (;;) {
		unsigned long flags = irq_save();
		int r;
		int found;

		r = take_dead_child(pid, code);
		found = r > 0 || has_child(pid);
		irq_restore(flags);
		if (r > 0)
			return r;
		if (!found)
			return -10;	/* ECHILD */
		task_sleep_ms(10);
	}
}

long task_try_wait_child(u32 pid, u32 *code)
{
	unsigned long flags = irq_save();
	int r;
	int found;

	r = take_dead_child(pid, code);
	if (r > 0) {
		irq_restore(flags);
		return r;
	}
	found = has_child(pid);
	irq_restore(flags);
	return found ? 0 : -10;
}

int task_signal(u32 pid, u32 sig)
{
	unsigned long flags = irq_save();
	struct task *t;
	int ret = -3;	/* ESRCH */

	for (t = all_head; t; t = t->all_next) {
		if (t->pid != pid)
			continue;
		if (sig == 0) {
			ret = 0;
			break;
		}
		if (t->state == TASK_DEAD) {
			ret = -3;
			break;
		}
		if (sig != 9 && task_has_signal_handler(t, sig)) {
			t->sig_pending |= 1u << sig;
			if (t->state == TASK_SLEEPING)
				task_wake(t);
			if (t == current)
				need_resched = 1;
			ret = 0;
			break;
		}
		t->flags |= TASK_FLAG_SIGNALED;
		t->exit_code = 128 + sig;
		if (t->state == TASK_SLEEPING)
			task_wake(t);
		if (t == current)
			need_resched = 1;
		ret = 0;
		break;
	}
	irq_restore(flags);
	return ret;
}

struct task *task_current(void)
{
	return current;
}

struct task *task_first(void)
{
	return all_head;
}

struct task *task_next(struct task *t)
{
	return t ? t->all_next : 0;
}

void sched_tick(void)
{
	struct task *t = current;
	int woken;

	if (t && t->state == TASK_RUNNING) {
		if (t->flags & TASK_FLAG_SIGNALED)
			need_resched = 1;
		if (t->ticks)
			t->ticks--;
		if (!t->ticks) {
			t->vruntime += (TASK_SLICE_TICKS * nice_charge(t->nice)) / 4;
			need_resched = 1;
		}
	}

	woken = wake_sleepers();
	if (woken)
		need_resched = 1;
}

int sched_needs_resched(void)
{
	return need_resched;
}
