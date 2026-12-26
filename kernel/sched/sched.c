/* SPDX-License-Identifier: GPL-2.0 */

#include <asm/io.h>
#include <kernel/errno.h>
#include <kernel/lapic.h>
#include <kernel/mm.h>
#include <kernel/pipe.h>
#include <kernel/printk.h>
#include <kernel/sched.h>
#include <kernel/security.h>
#include <kernel/smp.h>
#include <kernel/spinlock.h>
#include <kernel/string.h>
#include <kernel/timer.h>

#define STACK_SIZE 65536
#define STACK_PAGES (STACK_SIZE / 4096)
#define TASK_IO_MAX 4096

void switch_to(u64 *save_rsp, u64 new_rsp);
void fpu_enable(void);
void fpu_save(struct task_fpu *state);
void fpu_restore(struct task_fpu *state);
void fpu_default_init(struct task_fpu *state);
unsigned long irq_save_flags(void);
void irq_restore_flags(unsigned long flags);
void tss_set_rsp0(u64 rsp0);
u64 kernel_pagetable_cr3(void);
void user_enter_task(u64 cr3, u64 entry, u64 stack, u64 arg)
	__attribute__((sysv_abi));

extern u64 kernel_cr3_save;

#define MSR_FS_BASE		0xc0000100u
#define MSR_GS_BASE		0xc0000101u
#define MSR_KERNEL_GS_BASE	0xc0000102u
#define AP_IDLE_STACK_SIZE	16384

struct sched_cpu {
	struct sched_cpu *self;
	struct task *cur;
	struct task *ready;
	struct task *idle;
	volatile int resched;
};

static struct sched_cpu sched_percpu[SMP_MAX_CPUS];
static spinlock_t sched_lock = SPINLOCK_INIT;
static struct task ap_idle_tasks[SMP_MAX_CPUS];
static u8 ap_idle_stacks[SMP_MAX_CPUS][AP_IDLE_STACK_SIZE]
	__attribute__((aligned(16)));

static inline struct sched_cpu *this_cpu(void)
{
	struct sched_cpu *c;

	__asm__ volatile("movq %%gs:0, %0" : "=r"(c));
	return c;
}

#define current (this_cpu()->cur)
#define need_resched (this_cpu()->resched)

static void wrmsr_cpu(u32 msr, u64 value)
{
	u32 lo = (u32)value;
	u32 hi = (u32)(value >> 32);

	__asm__ volatile("wrmsr" : : "a"(lo), "d"(hi), "c"(msr) : "memory");
}

static u64 rdmsr_cpu(u32 msr)
{
	u32 lo;
	u32 hi;

	__asm__ volatile("rdmsr" : "=a"(lo), "=d"(hi) : "c"(msr));
	return ((u64)hi << 32) | lo;
}

static struct task main_task;
static struct task_signal main_signal;
static struct task_fpu default_fpu;

static struct task *all_head;
static struct task *sleep_head;
static u64 min_vruntime;
static u32 next_pid = 1;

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

static void enqueue_cpu(struct task *t, u32 cpu)
{
	struct task *prev = 0;
	struct task *cur = sched_percpu[cpu].ready;

	t->next = 0;
	while (cur && cur->vruntime <= t->vruntime) {
		prev = cur;
		cur = cur->next;
	}
	if (prev)
		prev->next = t;
	else
		sched_percpu[cpu].ready = t;
	t->next = cur;
	t->cpu = cpu;
}

static void sched_kick(u32 cpu)
{
	if (cpu >= (u32)SMP_MAX_CPUS)
		return;
	sched_percpu[cpu].resched = 1;
	if (cpu != smp_cpu_index() && cpu < (u32)smp_cpu_count &&
	    smp_cpus[cpu].online && !smp_cpus[cpu].bsp)
		smp_send_resched(cpu);
}

static u64 online_cpu_mask(void)
{
	u32 n = (u32)smp_cpu_count;

	if (n >= 64)
		return ~0ULL;
	return n ? ((1ULL << n) - 1) : 1;
}

static u64 task_allowed_mask(struct task *t)
{
	u64 mask = t->cpu_affinity ? t->cpu_affinity : online_cpu_mask();

	return mask & online_cpu_mask();
}

static int task_allowed_on_cpu(struct task *t, u32 cpu)
{
	if (cpu >= 64)
		return 0;
	return !!(task_allowed_mask(t) & (1ULL << cpu));
}

static u32 first_allowed_cpu(struct task *t)
{
	u64 mask = task_allowed_mask(t);
	u32 cpu;

	if (!mask)
		return 0;
	for (cpu = 0; cpu < (u32)smp_cpu_count && cpu < SMP_MAX_CPUS; cpu++)
		if (mask & (1ULL << cpu))
			return cpu;
	return 0;
}

static u32 task_home_cpu(struct task *t)
{
	if (t->flags & TASK_FLAG_USER)
		return first_allowed_cpu(t);
	if (t->cpu >= (u32)smp_cpu_count || t->cpu >= SMP_MAX_CPUS ||
	    !smp_cpus[t->cpu].online)
		return first_allowed_cpu(t);
	if (!task_allowed_on_cpu(t, t->cpu))
		return first_allowed_cpu(t);
	return t->cpu;
}

static void enqueue(struct task *t)
{
	u32 cpu = task_home_cpu(t);

	enqueue_cpu(t, cpu);
	sched_kick(cpu);
}

static struct task *dequeue_cpu(u32 cpu)
{
	struct task *t = sched_percpu[cpu].ready;

	if (!t) {
		for (u32 other = 0; other < (u32)smp_cpu_count &&
		     other < SMP_MAX_CPUS; other++) {
			struct task **link;

			if (other == cpu || !smp_cpus[other].online)
				continue;
			link = &sched_percpu[other].ready;
			while (*link && (((*link)->flags & TASK_FLAG_USER) ||
					 !task_allowed_on_cpu(*link, cpu)))
				link = &(*link)->next;
			if (!*link)
				continue;
			t = *link;
			*link = t->next;
			t->next = 0;
			t->cpu = cpu;
			break;
		}
	}
	if (!t)
		return 0;
	sched_percpu[cpu].ready = t->next;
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
	struct task *t;
	struct task_files *file_table;
	struct task_signal *sig;
	char *io_buf;
	u64 stack;
	u64 *sp;
	unsigned long flags;

	t = kzalloc(sizeof(*t));
	file_table = kzalloc(sizeof(*file_table));
	sig = kzalloc(sizeof(*sig));
	io_buf = kmalloc(TASK_IO_MAX);
	stack = alloc_pages(STACK_PAGES);
	if (!t || !io_buf || !stack || !file_table || !sig) {
		if (sig)
			kfree(sig);
		if (file_table)
			kfree(file_table);
		if (stack)
			free_pages(stack, STACK_PAGES);
		if (io_buf)
			kfree(io_buf);
		if (t)
			kfree(t);
		printk("sched: out of memory for task\n");
		return 0;
	}
	file_table->refs = 1;
	sig->refs = 1;

	flags = irq_save();
	spin_lock(&sched_lock);
	memset(t, 0, sizeof(*t));
	t->file_table = file_table;
	t->sig = sig;
	memcpy(&t->fpu, &default_fpu, sizeof(t->fpu));
	t->stack_slot = -1;
	t->io_buf = io_buf;
	t->stack_base = stack;

	t->pid = next_pid++;
	t->tgid = t->pid;
	t->state = TASK_READY;
	t->cpu = smp_cpu_index();
	t->cpu_affinity = online_cpu_mask();
	t->ticks = TASK_SLICE_TICKS;
	t->vruntime = min_vruntime;
	t->umask = current ? current->umask : 0022;
	t->parent_pid = TASK_PARENT_NONE;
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

	spin_unlock(&sched_lock);
	irq_restore(flags);
	return t;
}

static void task_link(struct task *t)
{
	unsigned long flags = irq_save();

	spin_lock(&sched_lock);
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
	spin_unlock(&sched_lock);
	irq_restore(flags);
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
			if (t->stack_base)
				free_pages(t->stack_base, STACK_PAGES);
			if (t->io_buf)
				kfree(t->io_buf);
			if (t->sig && --t->sig->refs == 0)
				kfree(t->sig);
			kfree(t);
		} else {
			prev = t;
		}
		t = next;
	}
}

void sched_init(void)
{
	memset(sched_percpu, 0, sizeof(sched_percpu));
	sched_percpu[0].self = &sched_percpu[0];
	wrmsr_cpu(MSR_GS_BASE, (u64)(uintptr_t)&sched_percpu[0]);
	wrmsr_cpu(MSR_KERNEL_GS_BASE, 0);
	fpu_enable();
	fpu_default_init(&default_fpu);
	memset(&main_task, 0, sizeof(main_task));
	memcpy(&main_task.fpu, &default_fpu, sizeof(main_task.fpu));

	main_task.pid = 0;
	main_task.tgid = 0;
	main_signal.refs = 1;
	main_task.sig = &main_signal;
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
	main_task.cpu = 0;
	main_task.cred.uid = 0;
	main_task.cred.gid = 0;
	main_task.cred.caps = SECURITY_ROOT_CAPS;
	strncpy(main_task.cred.domain, "sysadm_t",
		sizeof(main_task.cred.domain) - 1);
	strncpy(main_task.name, "main", TASK_NAME_LEN - 1);
	main_task.name[TASK_NAME_LEN - 1] = '\0';

	all_head = &main_task;
	current = &main_task;
	sched_percpu[0].idle = &main_task;
	kernel_cr3_save = kernel_pagetable_cr3();

	printk("sched: round-robin scheduler up (%u ms slice)\n",
	       TASK_SLICE_TICKS);
}

static void sched_idle_thread(void)
{
	for (;;) {
		schedule();
		__asm__ volatile("sti; hlt; cli" ::: "memory");
	}
}

void sched_prepare_ap_cpu(u32 cpu)
{
	struct task *t;
	const char *name = "idle.ap";

	if (cpu == 0 || cpu >= SMP_MAX_CPUS)
		return;
	t = &ap_idle_tasks[cpu];
	memset(t, 0, sizeof(*t));
	memcpy(&t->fpu, &default_fpu, sizeof(t->fpu));
	t->pid = 0;
	t->parent_pid = TASK_PARENT_NONE;
	t->state = TASK_RUNNING;
	t->cpu = cpu;
	t->ticks = TASK_SLICE_TICKS;
	t->stack_slot = -1;
	t->stack_base = (u64)(uintptr_t)ap_idle_stacks[cpu];
	t->kstack_top = t->stack_base + AP_IDLE_STACK_SIZE;
	t->fn = sched_idle_thread;
	t->cwd[0] = '/';
	t->cwd[1] = '\0';
	strncpy(t->name, name, TASK_NAME_LEN - 1);
	sched_percpu[cpu].self = &sched_percpu[cpu];
	sched_percpu[cpu].cur = t;
	sched_percpu[cpu].idle = t;
	sched_percpu[cpu].ready = 0;
	sched_percpu[cpu].resched = 0;
}

void sched_enter_ap_cpu(u32 cpu)
{
	wrmsr_cpu(MSR_GS_BASE, (u64)(uintptr_t)&sched_percpu[cpu]);
	wrmsr_cpu(MSR_KERNEL_GS_BASE, 0);
	fpu_enable();
	__asm__ volatile("sti" ::: "memory");
	sched_idle_thread();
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
			      const struct task_stdio *stdio,
			      void (*release)(struct task *),
			      const char *name, u32 parent_pid)
{
	struct task *t = task_alloc(name);

	if (!t)
		return 0;

	t->flags = TASK_FLAG_USER;
	if (stdio)
		t->stdio = *stdio;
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

struct task *task_create_thread(u64 entry, u64 stack, u64 arg, u64 fs_base,
				void *user_data,
				void (*release)(struct task *))
{
	struct task *cur = current;
	struct task *t;

	if (!cur || !(cur->flags & TASK_FLAG_USER) || !cur->file_table)
		return 0;
	t = task_alloc("thread");
	if (!t)
		return 0;

	kfree(t->file_table);
	t->file_table = cur->file_table;
	t->file_table->refs++;
	if (cur->sig) {
		kfree(t->sig);
		t->sig = cur->sig;
		t->sig->refs++;
	}
	t->flags = TASK_FLAG_USER | TASK_FLAG_THREAD;
	t->tgid = cur->tgid;
	t->parent_pid = TASK_PARENT_NONE;
	t->cred = cur->cred;
	t->umask = cur->umask;
	t->cpu_affinity = cur->cpu_affinity;
	strncpy(t->cwd, cur->cwd, sizeof(t->cwd) - 1);
	t->stdio = cur->stdio;
	t->cr3 = cur->cr3;
	t->user_entry = entry;
	t->user_stack = stack;
	t->user_arg = arg;
	t->fs_base = fs_base;
	t->user_data = user_data;
	t->release = release;
	task_link(t);
	return t;
}

static void orphan_children(u32 tgid)
{
	struct task *t;

	for (t = all_head; t; t = t->all_next) {
		if (t->parent_pid == tgid && (t->flags & TASK_FLAG_WAITABLE)) {
			t->flags &= ~TASK_FLAG_WAITABLE;
			t->parent_pid = TASK_PARENT_NONE;
		}
	}
}

static void mark_dead(struct task *t, u32 code)
{
	if (t->pid == t->tgid)
		orphan_children(t->tgid);
	task_files_close(t);
	t->exit_code = code;
	t->state = TASK_DEAD;
}

static int take_dead_child(u32 pid, u32 *code)
{
	struct task *t;

	for (t = all_head; t; t = t->all_next) {
		if (t->parent_pid != current->tgid ||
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
		if (t->parent_pid == current->tgid &&
		    (t->flags & TASK_FLAG_WAITABLE) &&
		    (pid == 0 || pid == 0xffffffffu || t->pid == pid))
			return 1;
	}
	return 0;
}

void schedule(void)
{
	unsigned long flags = irq_save();
	u32 cpu = smp_cpu_index();
	struct sched_cpu *sc = &sched_percpu[cpu];
	struct task *prev;
	struct task *next;

	spin_lock(&sched_lock);
	prev = sc->cur;
	task_reap(prev);

	if (prev->state == TASK_RUNNING &&
	    (prev->flags & TASK_FLAG_SIGNALED))
		mark_dead(prev, prev->exit_code);

	for (;;) {
		next = dequeue_cpu(cpu);
		if (!next) {
			next = sc->idle;
			break;
		}
		if (next->flags & TASK_FLAG_SIGNALED) {
			mark_dead(next, next->exit_code);
			continue;
		}
		break;
	}

	if (!next || next == prev) {
		if (prev->state == TASK_RUNNING)
			prev->ticks = TASK_SLICE_TICKS;
		sc->resched = 0;
		spin_unlock(&sched_lock);
		irq_restore(flags);
		return;
	}

	if (prev != sc->idle && prev->state == TASK_RUNNING) {
		prev->state = TASK_READY;
		enqueue_cpu(prev, cpu);
	}

	next->state = TASK_RUNNING;
	next->ticks = TASK_SLICE_TICKS;
	sc->cur = next;
	if (next->flags & TASK_FLAG_USER) {
		tss_set_rsp0(next->kstack_top);
		write_cr3(next->cr3);
	} else {
		write_cr3(kernel_cr3_save);
	}
	sc->resched = 0;

	spin_unlock(&sched_lock);
	prev->fs_base = rdmsr_cpu(MSR_FS_BASE);
	wrmsr_cpu(MSR_FS_BASE, next->fs_base);
	fpu_save(&prev->fpu);
	fpu_restore(&next->fpu);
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
	spin_lock(&sched_lock);
	current->sleep_until = get_jiffies() + ms;
	current->state = TASK_SLEEPING;
	sleep_queue_add(current);
	spin_unlock(&sched_lock);
	irq_restore(flags);

	for (;;) {
		schedule();
		flags = irq_save();
		spin_lock(&sched_lock);
		if (current->state != TASK_SLEEPING) {
			if (current->sleep_queued)
				sleep_queue_remove(current);
			current->sleep_until = 0;
			spin_unlock(&sched_lock);
			irq_restore(flags);
			return;
		}
		spin_unlock(&sched_lock);
		irq_restore(flags);
		__asm__ __volatile__("sti; hlt; cli" ::: "memory");
	}
}

void task_wait_input(u64 deadline)
{
	unsigned long flags;

	flags = irq_save();
	spin_lock(&sched_lock);
	current->wait_input = 1;
	current->sleep_until = deadline;
	current->state = TASK_SLEEPING;
	if (deadline)
		sleep_queue_add(current);
	spin_unlock(&sched_lock);
	irq_restore(flags);

	for (;;) {
		schedule();
		flags = irq_save();
		spin_lock(&sched_lock);
		if (current->state != TASK_SLEEPING) {
			if (current->sleep_queued)
				sleep_queue_remove(current);
			current->sleep_until = 0;
			current->wait_input = 0;
			spin_unlock(&sched_lock);
			irq_restore(flags);
			return;
		}
		spin_unlock(&sched_lock);
		irq_restore(flags);
		__asm__ __volatile__("sti; hlt; cli" ::: "memory");
	}
}

void sched_wake_input(void)
{
	unsigned long flags;
	struct task *t;

	flags = irq_save();
	spin_lock(&sched_lock);
	for (t = all_head; t; t = t->all_next) {
		if (t->wait_input && t->state == TASK_SLEEPING)
			task_wake(t);
	}
	spin_unlock(&sched_lock);
	irq_restore(flags);
}

long task_futex_wait(u64 key, u32 expected, u64 timeout_ms)
{
	unsigned long flags;
	u64 deadline;
	long ret;

	flags = irq_save();
	spin_lock(&sched_lock);
	if (!key || *(volatile u32 *)(uintptr_t)key != expected) {
		spin_unlock(&sched_lock);
		irq_restore(flags);
		return -11;	/* EAGAIN */
	}
	current->futex_key = key;
	current->futex_waiting = 1;
	deadline = timeout_ms ? get_jiffies() + timeout_ms : 0;
	current->sleep_until = deadline;
	if (deadline)
		sleep_queue_add(current);
	current->state = TASK_SLEEPING;
	spin_unlock(&sched_lock);
	irq_restore(flags);

	for (;;) {
		schedule();
		flags = irq_save();
		spin_lock(&sched_lock);
		if (!current->futex_waiting) {
			if (current->sleep_queued)
				sleep_queue_remove(current);
			current->sleep_until = 0;
			spin_unlock(&sched_lock);
			irq_restore(flags);
			return 0;
		}
		if (current->sig_pending & ~current->sig_blocked) {
			ret = -4;	/* EINTR */
		} else if (deadline && get_jiffies() >= deadline) {
			ret = -110;	/* ETIMEDOUT */
		} else {
			current->state = TASK_SLEEPING;
			if (deadline)
				sleep_queue_add(current);
			spin_unlock(&sched_lock);
			irq_restore(flags);
			continue;
		}
		current->futex_waiting = 0;
		current->futex_key = 0;
		if (current->sleep_queued)
			sleep_queue_remove(current);
		current->sleep_until = 0;
		spin_unlock(&sched_lock);
		irq_restore(flags);
		return ret;
	}
}

long task_futex_wake(u64 key, u32 count)
{
	unsigned long flags = irq_save();
	struct task *t;
	long woken = 0;

	spin_lock(&sched_lock);
	for (t = all_head; t && count; t = t->all_next) {
		if (!t->futex_waiting || t->futex_key != key ||
		    t->state != TASK_SLEEPING)
			continue;
		t->futex_waiting = 0;
		task_wake(t);
		count--;
		woken++;
	}
	spin_unlock(&sched_lock);
	irq_restore(flags);
	return woken;
}

int task_set_nice(u32 pid, int nice)
{
	unsigned long flags;
	struct task *t;

	if (nice < -20 || nice > 19)
		return -22;
	flags = irq_save();
	spin_lock(&sched_lock);
	for (t = all_head; t; t = t->all_next) {
		if (t->pid == pid) {
			t->nice = nice;
			spin_unlock(&sched_lock);
			irq_restore(flags);
			return 0;
		}
	}
	spin_unlock(&sched_lock);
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

	flags = irq_save();
	spin_lock(&sched_lock);
	mark_dead(current, code);
	spin_unlock(&sched_lock);
	irq_restore(flags);
	schedule();

	/* A dead task is never picked again; park it if it somehow returns. */
	for (;;)
		__asm__ __volatile__("sti; hlt; cli" ::: "memory");
}

void task_exit_code_futex(u32 code, u64 futex_key)
{
	unsigned long flags = irq_save();

	spin_lock(&sched_lock);
	mark_dead(current, code);
	spin_unlock(&sched_lock);
	irq_restore(flags);
	/* Waking after mark_dead lets joiners reclaim the user stack safely. */
	if (futex_key)
		(void)task_futex_wake(futex_key, 0x7fffffff);
	schedule();
	for (;;)
		__asm__ __volatile__("sti; hlt; cli" ::: "memory");
}

void task_exit_group(u32 code)
{
	unsigned long flags = irq_save();
	struct task *t;

	spin_lock(&sched_lock);
	for (t = all_head; t; t = t->all_next) {
		if (t == current || t->tgid != current->tgid ||
		    t->state == TASK_DEAD)
			continue;
		t->flags |= TASK_FLAG_SIGNALED;
		t->exit_code = code;
		if (t->state == TASK_SLEEPING)
			task_wake(t);
	}
	mark_dead(current, code);
	spin_unlock(&sched_lock);
	irq_restore(flags);
	schedule();

	for (;;)
		__asm__ __volatile__("sti; hlt; cli" ::: "memory");
}

long task_wait_child(u32 pid, u32 *code)
{
	for (;;) {
		unsigned long flags = irq_save();
		int r;
		int found;

		spin_lock(&sched_lock);
		r = take_dead_child(pid, code);
		found = r > 0 || has_child(pid);
		spin_unlock(&sched_lock);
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

	spin_lock(&sched_lock);
	r = take_dead_child(pid, code);
	if (r > 0) {
		spin_unlock(&sched_lock);
		irq_restore(flags);
		return r;
	}
	found = has_child(pid);
	spin_unlock(&sched_lock);
	irq_restore(flags);
	return found ? 0 : -10;
}

int task_signal_tgid(u32 tgid, u32 sig)
{
	unsigned long flags = irq_save();
	struct task *t;
	struct task *target = 0;
	int ret = -3;	/* ESRCH */

	if (!sig)
		sig = 0;
	spin_lock(&sched_lock);
	for (t = all_head; t; t = t->all_next) {
		if (t->tgid != tgid)
			continue;
		if (sig == 0) {
			ret = t->state == TASK_DEAD ? -3 : 0;
			if (ret == 0)
				break;
			continue;
		}
		if (t->state == TASK_DEAD)
			continue;
		ret = 0;
		if (sig != 9 && task_has_signal_handler(t, sig)) {
			if (!target)
				target = t;
			continue;
		}
		t->flags |= TASK_FLAG_SIGNALED;
		t->exit_code = 128 + sig;
		if (t->state == TASK_SLEEPING)
			task_wake(t);
		if (t == current)
			need_resched = 1;
	}
	if (target && sig != 9) {
		target->sig_pending |= 1u << sig;
		if (target->state == TASK_SLEEPING)
			task_wake(target);
		if (target == current)
			need_resched = 1;
	}
	spin_unlock(&sched_lock);
	irq_restore(flags);
	return ret;
}

int task_signal(u32 pid, u32 sig)
{
	unsigned long flags = irq_save();
	struct task *t;
	int ret = -3;	/* ESRCH */

	spin_lock(&sched_lock);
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
	spin_unlock(&sched_lock);
	irq_restore(flags);
	return ret;
}

struct task *task_current(void)
{
	return current;
}

long task_set_fs_base(u64 base)
{
	unsigned long flags = irq_save();

	current->fs_base = base;
	wrmsr_cpu(MSR_FS_BASE, base);
	irq_restore(flags);
	return 0;
}

u64 task_get_fs_base(void)
{
	return current->fs_base;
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
	unsigned long flags = irq_save();
	struct task *t = current;
	int woken;

	spin_lock(&sched_lock);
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
	spin_unlock(&sched_lock);
	irq_restore(flags);
}

int sched_needs_resched(void)
{
	return need_resched;
}

static int affinity_target_locked(u32 pid, struct task **out)
{
	struct task *t;

	if (!pid)
		pid = current->pid;
	for (t = all_head; t; t = t->all_next) {
		if (t->pid == pid) {
			*out = t;
			return 0;
		}
	}
	/* A process id selects the thread-group leader. */
	for (t = all_head; t; t = t->all_next) {
		if (t->tgid == pid && t->pid == t->tgid) {
			*out = t;
			return 0;
		}
	}
	return -ESRCH;
}

long task_get_affinity(u32 pid, u64 *mask)
{
	unsigned long flags;
	struct task *t;
	long ret;

	if (!mask)
		return -EINVAL;
	flags = irq_save();
	spin_lock(&sched_lock);
	ret = affinity_target_locked(pid, &t);
	if (ret == 0)
		*mask = task_allowed_mask(t);
	spin_unlock(&sched_lock);
	irq_restore(flags);
	return ret;
}

long task_set_affinity(u32 pid, u64 mask)
{
	unsigned long flags;
	struct task *t;
	u64 allowed;
	long ret;

	allowed = mask & online_cpu_mask();
	if (!allowed)
		return -EINVAL;
	flags = irq_save();
	spin_lock(&sched_lock);
	ret = affinity_target_locked(pid, &t);
	if (ret == 0) {
		t->cpu_affinity = allowed;
		if (t == current)
			sched_kick(smp_cpu_index());
	}
	spin_unlock(&sched_lock);
	irq_restore(flags);
	return ret;
}
