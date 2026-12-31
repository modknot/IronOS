/* SPDX-License-Identifier: GPL-2.0 */
#include "syscall-internal.h"

long sys_get_affinity(u64 pid, u64 out_addr)
{
	u64 mask = 0;
	u64 cr3 = read_cr3();
	long ret;

	if (!user_range_mapped(cr3, out_addr, sizeof(mask)))
		return -EFAULT;
	ret = task_get_affinity((u32)pid, &mask);
	if (ret < 0)
		return ret;
	memcpy((void *)(uintptr_t)out_addr, &mask, sizeof(mask));
	return 0;
}

long sys_set_affinity(u64 pid, u64 mask)
{
	return task_set_affinity((u32)pid, mask);
}

long sys_unix_listen(struct task *task, u64 addr, u64 backlog)
{
	char path[PATH_MAX];
	long ret;

	ret = copy_normalized_path(task, addr, path, sizeof(path));
	if (ret < 0)
		return ret;
	return unix_listen_open(path, (int)backlog);
}

long sys_unix_connect(struct task *task, u64 addr, u64 out_addr)
{
	char path[PATH_MAX];
	int fds[2];
	u64 cr3 = read_cr3();
	long ret;

	ret = copy_normalized_path(task, addr, path, sizeof(path));
	if (ret < 0)
		return ret;
	if (!user_range_mapped(cr3, out_addr, sizeof(fds)))
		return -EFAULT;
	ret = unix_connect(task, path, fds);
	if (ret < 0)
		return ret;
	memcpy((void *)(uintptr_t)out_addr, fds, sizeof(fds));
	return 0;
}

long sys_unix_accept(struct task *task, u64 listener, u64 out_addr)
{
	int fds[2];
	u64 cr3 = read_cr3();
	long ret;

	if (!user_range_mapped(cr3, out_addr, sizeof(fds)))
		return -EFAULT;
	ret = unix_accept(task, (long)listener, fds);
	if (ret < 0)
		return ret;
	memcpy((void *)(uintptr_t)out_addr, fds, sizeof(fds));
	return 0;
}

long sys_pipe(struct task *task, u64 addr)
{
	int fds[2];
	int slots[2] = { -1, -1 };
	u64 cr3 = read_cr3();
	struct pipe *p;
	int i;
	int j;

	if (!user_range_mapped(cr3, addr, sizeof(fds)))
		return -EFAULT;
	for (i = 0, j = 0; i < TASK_FILE_MAX && j < 2; i++) {
		if (!task->file_table->files[i].inode && !task->file_table->files[i].pipe)
			slots[j++] = i;
	}
	if (j < 2)
		return -ENOSPC;
	p = pipe_create();
	if (!p)
		return -ENOMEM;
	task->file_table->files[slots[0]].inode = 0;
	task->file_table->files[slots[0]].pipe = p;
	task->file_table->files[slots[0]].pipe_write = 0;
	task->file_table->files[slots[0]].flags = OPEN_READ;
	task->file_table->files[slots[0]].pos_ref = 0;
	task->file_table->files[slots[1]].inode = 0;
	task->file_table->files[slots[1]].pipe = p;
	task->file_table->files[slots[1]].pipe_write = 1;
	task->file_table->files[slots[1]].flags = OPEN_WRITE;
	task->file_table->files[slots[1]].pos_ref = 0;
	fds[0] = slots[0];
	fds[1] = slots[1];
	memcpy((void *)(uintptr_t)addr, fds, sizeof(fds));
	return 0;
}

long sys_dup2(struct task *task, u64 oldfd, u64 newfd)
{
	struct task_file *oldf;
	struct task_file *newf;

	if (oldfd >= TASK_FILE_MAX || newfd >= TASK_FILE_MAX)
		return -EBADF;
	oldf = file_handle(task, oldfd);
	if (!oldf)
		return -EBADF;
	if (oldfd == newfd)
		return (long)newfd;
	newf = &task->file_table->files[newfd];
	if (newf->inode || newf->pipe)
		task_file_clear(newf);
	*newf = *oldf;
	if (newf->pipe)
		pipe_dup(newf->pipe, newf->pipe_write);
	if (newf->pos_ref)
		newf->pos_ref->refs++;
	return (long)newfd;
}

long sys_fstat(struct task *task, u64 handle, u64 out_addr)
{
	struct user_stat_block block;
	struct task_file *file;
	struct inode *inode;
	u64 cr3 = read_cr3();

	file = file_handle(task, handle);
	if (!file)
		return -EBADF;
	if (!user_range_mapped(cr3, out_addr, sizeof(block)))
		return -EFAULT;
	memset(&block, 0, sizeof(block));
	inode = file->inode;
	if (inode) {
		block.size = inode->size;
		block.mode = inode->mode;
		block.uid = inode->uid;
		block.gid = inode->gid;
		block.ino = inode->ino;
		strncpy(block.label, inode->label, sizeof(block.label) - 1);
	} else {
		block.mode = 0010000;
	}
	memcpy((void *)(uintptr_t)out_addr, &block, sizeof(block));
	return 0;
}

long sys_dup(struct task *task, u64 oldfd)
{
	struct task_file *oldf;
	int i;

	oldf = file_handle(task, oldfd);
	if (!oldf)
		return -EBADF;
	for (i = 0; i < TASK_FILE_MAX; i++) {
		struct task_file *slot = &task->file_table->files[i];

		if (slot->inode || slot->pipe)
			continue;
		*slot = *oldf;
		if (slot->pipe)
			pipe_dup(slot->pipe, slot->pipe_write);
		if (slot->pos_ref)
			slot->pos_ref->refs++;
		return i;
	}
	return -ENOSPC;
}

s64 sys_mmap(u64 addr, u64 length, u64 prot, u64 flags)
{
	u64 result;

	if (!length || (prot & ~(u64)7))
		return -EINVAL;
	if (!(flags & 1))
		return -ENOTSUP;
	if (flags & ~(u64)7)
		return -EINVAL;
	if (flags & 4) {
		if (!addr)
			return -EINVAL;
		result = user_mem_map_at(addr, length, (u32)prot);
		return (s64)result;
	}
	if (addr)
		return -ENOTSUP;
	result = user_mem_map(length, (u32)prot);
	return (s64)result;
}

long sys_mprotect(u64 addr, u64 length, u64 prot)
{
	if (prot & ~(u64)7)
		return -EINVAL;
	return user_mem_protect(addr, length, (u32)prot);
}

long sys_munmap(u64 addr, u64 length)
{
	return user_mem_unmap(addr, length);
}

__attribute__((noreturn)) void sys_exit_futex(struct task *task,
						    u64 done_addr, u64 code)
{
	u64 key = 0;

	if (done_addr && !(done_addr & 3) &&
	    user_range_mapped(task->cr3, done_addr, sizeof(u32))) {
		key = rust_vmm_translate(task->cr3, done_addr);
		if (key)
			*(volatile u32 *)(uintptr_t)key = 1;
	}
	task_exit_code_futex((u32)code, key);
}

long sys_futex(struct task *task, u64 uaddr, u64 op, u64 val,
		      u64 timeout_ms)
{
	u64 key;
	u32 kind = (u32)op & 0x7f;

	if (uaddr & 3)
		return -EINVAL;
	if (!user_range_mapped(task->cr3, uaddr, sizeof(u32)))
		return -EFAULT;
	key = rust_vmm_translate(task->cr3, uaddr);
	if (!key)
		return -EFAULT;
	if (kind == 0)
		return task_futex_wait(key, (u32)val, timeout_ms);
	if (kind == 1)
		return task_futex_wake(key, (u32)val);
	return -ENOSYS;
}

u64 sys_mmap_file_at(struct task *task, u64 fd, u64 length, u64 prot,
			    u64 offset)
{
	struct task_file *file = file_handle(task, fd);
	u64 saved;
	u64 addr;
	long ret;

	if (!file || file->pipe || !file->inode)
		return (u64)-EBADF;
	if (!(file->flags & OPEN_READ) || !S_ISREG(file->inode->mode))
		return (u64)-EINVAL;
	if (prot & ~(u64)7)
		return (u64)-EINVAL;
	if (!length || (offset & (PAGE_SIZE - 1)))
		return (u64)-EINVAL;
	addr = user_mem_map(length, (u32)prot | 2);
	if ((s64)addr < 0)
		return addr;
	saved = task_file_pos_get(file);
	task_file_pos_set(file, (long)offset);
	ret = sys_file_read(task, fd, addr, length);
	task_file_pos_set(file, saved);
	if (ret < 0)
		return (u64)ret;
	if (!(prot & 2) && user_mem_protect(addr, length, (u32)prot) < 0)
		return (u64)-ENOMEM;
	return addr;
}

u64 sys_mmap_file(struct task *task, u64 fd, u64 length, u64 prot,
			 u64 flags)
{
	if (flags)
		return (u64)-EINVAL;
	return sys_mmap_file_at(task, fd, length, prot, 0);
}

long sys_msync_file(struct task *task, u64 fd, u64 addr, u64 length,
			   u64 offset)
{
	struct task_file *file = file_handle(task, fd);
	u64 saved;
	long ret;

	if (!file || file->pipe || !file->inode)
		return -EBADF;
	if (!(file->flags & OPEN_WRITE) || !S_ISREG(file->inode->mode))
		return -EINVAL;
	saved = task_file_pos_get(file);
	task_file_pos_set(file, offset);
	ret = sys_file_write(task, fd, addr, length);
	task_file_pos_set(file, saved);
	return ret;
}

long sys_procs(struct task *task, u64 addr, u64 max)
{
	struct user_proc_block blocks[128];
	struct task *t;
	u64 cr3 = read_cr3();
	size_t count = 0;
	size_t i;

	(void)task;
	if (max > 128)
		max = 128;
	if (!max)
		return 0;
	if (!user_range_mapped(cr3, addr,
			       max * sizeof(struct user_proc_block)))
		return -EFAULT;
	for (t = task_first(); t && count < max; t = task_next(t)) {
		memset(&blocks[count], 0, sizeof(blocks[count]));
		blocks[count].pid = t->pid;
		blocks[count].parent_pid = t->parent_pid;
		blocks[count].state = t->state;
		blocks[count].flags = t->flags;
		memcpy(blocks[count].name, t->name, TASK_NAME_LEN);
		blocks[count].name[TASK_NAME_LEN - 1] = '\0';
		blocks[count].cpu_ticks = t->cpu_ticks;
		blocks[count].start_ms = t->start_ms;
		blocks[count].rss_pages = user_image_resident_pages(t);
		count++;
	}
	if (count)
		memcpy((void *)(uintptr_t)addr, blocks,
		       count * sizeof(struct user_proc_block));
	return (long)count;
}

long sys_kill(struct task *task, u64 pid, u64 sig)
{
	struct task *t;
	int ret = -ESRCH;

	if (sig > 31)
		return -EINVAL;
	for (t = task_first(); t; t = task_next(t)) {
		if (t->tgid != pid)
			continue;
		if (task->cred.uid != 0 && task->cred.uid != t->cred.uid)
			return -EPERM;
		ret = task_signal_tgid((u32)pid, (u32)sig);
		break;
	}
	return ret;
}

long sys_tkill(struct task *task, u64 tid, u64 sig)
{
	struct task *t;
	int ret = -ESRCH;

	if (sig > 31)
		return -EINVAL;
	for (t = task_first(); t; t = task_next(t)) {
		if (t->pid != tid)
			continue;
		if (task->cred.uid != 0 && task->cred.uid != t->cred.uid)
			return -EPERM;
		ret = task_signal((u32)tid, (u32)sig);
		break;
	}
	return ret;
}

long sys_sigaction(struct task *task, u64 sig, u64 handler,
			  u64 restorer)
{
	return task_sigaction(task, (u32)sig, handler, restorer);
}

long sys_rt_sigaction(struct task *task, u64 sig, u64 handler,
			     u64 restorer, u64 flags)
{
	if (flags & ~(u64)(IRONOS_SA_SIGINFO | IRONOS_SA_ONSTACK |
			   IRONOS_SA_RESTART | IRONOS_SA_NODEFER))
		return -EINVAL;
	return task_rt_sigaction(task, (u32)sig, handler, restorer,
				 (u32)flags);
}

long sys_sigprocmask(struct task *task, u64 how, u64 set_addr,
			    u64 old_addr)
{
	u64 cr3 = read_cr3();
	u32 old = task->sig_blocked;
	u32 set = 0;
	u32 mask;
	u32 next;

	if (how != IRONOS_SIG_BLOCK && how != IRONOS_SIG_UNBLOCK &&
	    how != IRONOS_SIG_SETMASK)
		return -EINVAL;
	if (set_addr) {
		if (!user_range_mapped(cr3, set_addr, sizeof(set)))
			return -EFAULT;
		memcpy(&set, (const void *)(uintptr_t)set_addr, sizeof(set));
	}
	if (old_addr) {
		if (!user_range_writable(cr3, old_addr, sizeof(old)))
			return -EFAULT;
		memcpy((void *)(uintptr_t)old_addr, &old, sizeof(old));
	}
	if (!set_addr)
		return 0;
	mask = set & 0x7ffffffeU & ~(1U << IRONOS_SIGKILL);
	if (how == IRONOS_SIG_BLOCK)
		next = old | mask;
	else if (how == IRONOS_SIG_UNBLOCK)
		next = old & ~mask;
	else
		next = mask;
	task->sig_blocked = next;
	return 0;
}

long sys_sigaltstack(struct task *task, u64 ss_addr, u64 old_addr)
{
	struct ironos_stack ss;
	struct ironos_stack old;
	u64 cr3 = read_cr3();
	u64 sp;
	u64 size;
	u64 page;

	memset(&old, 0, sizeof(old));
	if (!task->sig_alt_sp) {
		old.ss_flags = IRONOS_SS_DISABLE;
	} else {
		old.ss_sp = (void *)(uintptr_t)task->sig_alt_sp;
		old.ss_size = task->sig_alt_size;
		old.ss_flags = task->sig_alt_flags & IRONOS_SS_ONSTACK;
	}
	if (old_addr) {
		if (!user_range_writable(cr3, old_addr, sizeof(old)))
			return -EFAULT;
		memcpy((void *)(uintptr_t)old_addr, &old, sizeof(old));
	}
	if (!ss_addr)
		return 0;
	if (task->sig_alt_flags & IRONOS_SS_ONSTACK)
		return -EPERM;
	if (!user_range_mapped(cr3, ss_addr, sizeof(ss)))
		return -EFAULT;
	memcpy(&ss, (const void *)(uintptr_t)ss_addr, sizeof(ss));
	if (ss.ss_flags == IRONOS_SS_DISABLE) {
		task->sig_alt_sp = 0;
		task->sig_alt_size = 0;
		task->sig_alt_flags = IRONOS_SS_DISABLE;
		return 0;
	}
	if (ss.ss_flags != 0 || !ss.ss_sp || ss.ss_size < 2048)
		return -EINVAL;
	sp = (u64)(uintptr_t)ss.ss_sp;
	size = ss.ss_size;
	if (sp < USER_CODE_BASE || sp + size < sp ||
	    sp + size > USER_REGION_END)
		return -ENOMEM;
	for (page = sp & ~0xfffULL; page < sp + size; page += 4096) {
		if (!user_range_mapped(cr3, page, 1))
			return -ENOMEM;
	}
	task->sig_alt_sp = sp;
	task->sig_alt_size = size;
	task->sig_alt_flags = 0;
	return 0;
}
