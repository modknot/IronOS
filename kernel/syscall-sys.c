/* SPDX-License-Identifier: GPL-2.0 */
#include "syscall-internal.h"

long sys_console_read(struct task *task, u64 addr, u64 length)
{
	char kbuf[248];
	u64 cr3 = read_cr3();
	int n;
	size_t copy;

	if (!length)
		return 0;
	if (!user_range_mapped(cr3, addr, 1))
		return -EFAULT;
	if (length > sizeof(kbuf))
		length = sizeof(kbuf);
	if (task->stdio.in_inode) {
		n = (int)vfs_read(task->stdio.in_inode, kbuf,
				  (size_t)length, task->stdio.in_pos);
		if (n > 0)
			task->stdio.in_pos += (u64)n;
		if (n <= 0)
			return n < 0 ? n : 0;
	} else if (task->stdio.stdin_pipe) {
		n = (int)pipe_read(task->stdio.stdin_pipe, kbuf,
				   (u32)length);
		if (n <= 0)
			return n;
	} else {
		for (;;) {
			u32 fg;

			if (task->flags & TASK_FLAG_SIGNALED)
				return -EINTR;
			fg = tty_get_fg();
			if (!fg) {
				tty_set_fg(task->tgid);
				fg = task->tgid;
			}
			if (fg != task->tgid)
				return -EPERM;
			n = tty_poll_raw(kbuf, (size_t)length);
			if (n > 0)
				break;
			task_sleep_ms(5);
		}
	}
	copy = (size_t)n;
	if (copy > length)
		copy = (size_t)length;
	if (!user_range_mapped(cr3, addr, copy))
		return -EFAULT;
	memcpy((void *)(uintptr_t)addr, kbuf, copy);
	return (long)copy;
}

long sys_console_poll(struct task *task, u64 addr, u64 length)
{
	char kbuf[248];
	u64 cr3 = read_cr3();
	int n;

	(void)task;
	if (!length)
		return 0;
	if (!user_range_mapped(cr3, addr, 1))
		return -EFAULT;
	if (length > sizeof(kbuf))
		length = sizeof(kbuf);
	n = tty_poll_raw(kbuf, (size_t)length);
	if (n <= 0)
		return n;
	if (!user_range_mapped(cr3, addr, (u64)n))
		return -EFAULT;
	memcpy((void *)(uintptr_t)addr, kbuf, (size_t)n);
	return (long)n;
}

long sys_trywait(u64 pid, u64 code_addr)
{
	u32 code = 0;
	u64 cr3 = read_cr3();
	long r = task_try_wait_child((u32)pid, &code);

	if (r > 0 && code_addr) {
		if (!user_range_mapped(cr3, code_addr, sizeof(code)))
			return -EFAULT;
		memcpy((void *)(uintptr_t)code_addr, &code, sizeof(code));
	}
	return r;
}

long sys_tty_set_fg(u64 pid)
{
	tty_set_fg((u32)pid);
	return 0;
}

long sys_tty_set_login(u64 addr)
{
	char name[64];

	if (!addr) {
		tty_set_login(NULL);
		return 0;
	}
	if (copy_user_path(addr, name, sizeof(name)) < 0)
		return -EFAULT;
	tty_set_login(name);
	return 0;
}

long sys_tty_feed(u64 c)
{
	tty_input_char((int)c);
	return 0;
}

long sys_tty_enable(u64 enabled)
{
	tty_set_enabled((int)enabled);
	return 0;
}

long sys_input_poll(u64 addr, u64 max)
{
	struct ironos_input_event events[64];
	u64 cr3 = read_cr3();
	int n;

	if (max > ARRAY_SIZE(events))
		max = ARRAY_SIZE(events);
	if (max && !user_range_mapped(cr3, addr,
				      max * sizeof(struct ironos_input_event)))
		return -EFAULT;
	n = input_poll(events, (size_t)max);
	if (n > 0)
		memcpy((void *)(uintptr_t)addr, events,
		       (size_t)n * sizeof(struct ironos_input_event));
	return n;
}

long sys_input_inject(struct task *task, u64 addr)
{
	struct ironos_input_event ev;
	u64 cr3 = read_cr3();

	if (!task || task->cred.uid != 0)
		return -EPERM;
	if (!user_range_mapped(cr3, addr, sizeof(ev)))
		return -EFAULT;
	memcpy(&ev, (const void *)(uintptr_t)addr, sizeof(ev));
	if (ev.type == IRONOS_INPUT_KEY) {
		if (ev.a < 0 || ev.a > 255)
			return -EINVAL;
	} else if (ev.type == IRONOS_INPUT_MOUSE_ABS) {
		if (ev.a < 0 || ev.b < 0 || ev.a > 16384 || ev.b > 16384)
			return -EINVAL;
	} else if (ev.type != IRONOS_INPUT_MOUSE) {
		return -EINVAL;
	}
	if (input_inject(&ev) < 0)
		return -EAGAIN;
	sched_wake_input();
	return 0;
}

long sys_input_wait(u64 addr, u64 max, u64 timeout_ms)
{
	struct ironos_input_event events[64];
	u64 cr3 = read_cr3();
	u64 deadline = 0;
	int n;

	if (!max)
		return 0;
	if (max > ARRAY_SIZE(events))
		max = ARRAY_SIZE(events);
	if (!user_range_writable(cr3, addr,
				 max * sizeof(struct ironos_input_event)))
		return -EFAULT;
	if (timeout_ms) {
		if (timeout_ms > 600000)
			timeout_ms = 600000;
		deadline = get_jiffies() + timeout_ms;
	}
	n = input_poll(events, (size_t)max);
	if (!n) {
		if (deadline && get_jiffies() >= deadline)
			return 0;
		task_wait_input(deadline);
		n = input_poll(events, (size_t)max);
	}
	if (n <= 0)
		return 0;
	memcpy((void *)(uintptr_t)addr, events,
	       (size_t)n * sizeof(struct ironos_input_event));
	return n;
}

long sys_setnice(u32 pid, s64 value)
{
	struct task *task = task_current();

	if (value < -20 || value > 19)
		return -EINVAL;
	if (!task || !security_has_cap(CAP_SETUID)) {
		if (!task || pid != task->pid)
			return -EPERM;
		if (value < task->nice)
			return -EPERM;
	}
	return task_set_nice(pid, (int)value);
}

long sys_console_generation(void)
{
	return (long)console_generation_get();
}

long sys_display_info(u64 addr)
{
	struct ironos_display info;
	u64 cr3 = read_cr3();

	if (!user_range_mapped(cr3, addr, sizeof(info)))
		return -EFAULT;
	if (display_info(&info) < 0)
		return -ENODEV;
	memcpy((void *)(uintptr_t)addr, &info, sizeof(info));
	return 0;
}

s64 sys_display_map(void)
{
	void *map = display_map_user();

	if ((s64)(uintptr_t)map < 0)
		return -ENODEV;
	return (s64)(uintptr_t)map;
}

long sys_auth_status(void)
{
	u64 cr3 = read_cr3();
	long ret;

	ret = authsys_status();
	return ret;
}

long sys_auth_root_setup(u64 pw_addr)
{
	char pw[128];
	u64 cr3 = read_cr3();
	long ret;

	if (copy_user_path(pw_addr, pw, sizeof(pw)) < 0)
		return -EFAULT;
	ret = authsys_root_setup(pw);
	return ret;
}

long sys_auth_login(u64 name_addr, u64 pw_addr)
{
	char name[64];
	char pw[128];
	u64 cr3 = read_cr3();
	long ret;

	if (copy_user_path(name_addr, name, sizeof(name)) < 0 ||
	    copy_user_path(pw_addr, pw, sizeof(pw)) < 0)
		return -EFAULT;
	ret = authsys_login(name, pw);
	return ret;
}

long sys_auth_whoami(u64 addr, u64 size)
{
	char name[64];
	u64 cr3 = read_cr3();
	int ret;

	if (!size || size > sizeof(name))
		size = sizeof(name);
	ret = authsys_whoami(name, (size_t)size);
	if (ret < 0)
		return ret;
	if (!user_range_mapped(cr3, addr, strlen(name) + 1))
		return -EFAULT;
	memcpy((void *)(uintptr_t)addr, name, strlen(name) + 1);
	return 0;
}

long sys_auth_verify_current(u64 pw_addr)
{
	char pw[128];
	u64 cr3 = read_cr3();
	long ret;

	if (copy_user_path(pw_addr, pw, sizeof(pw)) < 0)
		return -EFAULT;
	ret = authsys_verify_current(pw);
	return ret;
}

long sys_auth_add_user(u64 name_addr, u64 pw_addr)
{
	char name[64];
	char pw[128];
	u64 cr3 = read_cr3();
	long ret;

	if (copy_user_path(name_addr, name, sizeof(name)) < 0 ||
	    copy_user_path(pw_addr, pw, sizeof(pw)) < 0)
		return -EFAULT;
	ret = authsys_add_user(name, pw);
	return ret;
}

long sys_auth_del_user(u64 name_addr)
{
	char name[64];
	u64 cr3 = read_cr3();
	long ret;

	if (copy_user_path(name_addr, name, sizeof(name)) < 0)
		return -EFAULT;
	ret = authsys_del_user(name);
	return ret;
}

long sys_auth_passwd(u64 name_addr, u64 old_addr, u64 new_addr)
{
	char name[64];
	char oldpw[128];
	char newpw[128];

	if (name_addr) {
		if (copy_user_path(name_addr, name, sizeof(name)) < 0)
			return -EFAULT;
	} else {
		name[0] = '\0';
	}
	if (copy_user_path(old_addr, oldpw, sizeof(oldpw)) < 0 ||
	    copy_user_path(new_addr, newpw, sizeof(newpw)) < 0)
		return -EFAULT;
	{
		u64 cr3 = read_cr3();
		long ret;

		ret = authsys_passwd(name, oldpw, newpw);
		return ret;
	}
}

long sys_auth_escalate(u64 pw_addr)
{
	char pw[128];
	u64 cr3 = read_cr3();
	long ret;

	if (copy_user_path(pw_addr, pw, sizeof(pw)) < 0)
		return -EFAULT;
	ret = authsys_escalate(pw);
	return ret;
}

long sys_getcred(u64 addr)
{
	struct ironos_cred cred;
	u64 cr3 = read_cr3();

	if (!user_range_mapped(cr3, addr, sizeof(cred)))
		return -EFAULT;
	memset(&cred, 0, sizeof(cred));
	if (authsys_getcred(&cred) < 0)
		return -ENOENT;
	memcpy((void *)(uintptr_t)addr, &cred, sizeof(cred));
	return 0;
}

long sys_setcred(u64 addr)
{
	struct ironos_cred cred;
	u64 cr3 = read_cr3();

	if (!user_range_mapped(cr3, addr, sizeof(cred)))
		return -EFAULT;
	memcpy(&cred, (const void *)(uintptr_t)addr, sizeof(cred));
	return authsys_setcred(&cred);
}
