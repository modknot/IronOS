/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Dispatcher. Runs on the task's kernel stack with the user page table
 * active; its PML4 shares the supervisor-only kernel direct map, so VFS,
 * driver and framebuffer paths need no CR3 switch.
 */

#include "syscall-internal.h"

static int user_range_mapped_limit(u64 space, u64 addr, u64 len, u64 max)
{
	u64 end;
	u64 page;

	if (addr < USER_CODE_BASE || addr >= USER_REGION_END ||
	    len > max || addr + len < addr ||
	    addr + len > USER_REGION_END)
		return 0;
	if (!len)
		return 1;

	end = addr + len - 1;
	for (page = addr & ~0xfffULL; page <= end; page += 0x1000) {
		if (!rust_vmm_translate(space, page)) {
			struct task *task = task_current();

			if (task && task->cr3 == space)
				(void)user_handle_page_fault(page);
		}
		if (!rust_vmm_translate(space, page))
			return 0;
	}
	return 1;
}

static int user_range_mapped(u64 space, u64 addr, u64 len)
{
	return user_range_mapped_limit(space, addr, len, USER_IO_MAX);
}

static int user_range_writable(u64 space, u64 addr, u64 len)
{
	u64 end;
	u64 page;

	if (!user_range_mapped_limit(space, addr, len, USER_COPY_MAX))
		return 0;
	if (!len)
		return 1;
	end = addr + len - 1;
	for (page = addr & ~0xfffULL; page <= end; page += 0x1000) {
		if (!rust_vmm_user_writable(space, page))
			return 0;
	}
	return 1;
}

static int copy_user_path(u64 addr, char *dst, size_t size)
{
	u64 cr3 = read_cr3();
	size_t i;

	if (addr < USER_CODE_BASE || addr >= USER_REGION_END)
		return -EFAULT;
	for (i = 0; i < size; i++) {
		char c;

		if ((i == 0 || ((addr + i) & 0xfff) == 0) &&
		    !user_range_mapped(cr3, addr + i, 1))
			return -EFAULT;
		c = *(const char *)(uintptr_t)(addr + i);
		dst[i] = c;
		if (!c)
			return 0;
	}
	return -ENAMETOOLONG;
}

/*
 * Resolve a user path against task->cwd and collapse "." / ".." / repeated
 * slashes lexically.  VFS path walks take absolute paths.
 */
static int normalize_path(const struct task *task, const char *in, char *out,
			  size_t size)
{
	size_t olen = 0;
	const char *p;

	if (!in[0] || size < 2)
		return !in[0] ? -EINVAL : -ENAMETOOLONG;
	if (in[0] == '/') {
		out[0] = '/';
		out[1] = '\0';
		olen = 1;
		p = in;
	} else {
		size_t clen = strlen(task->cwd);

		if (!clen || task->cwd[0] != '/' || clen >= size)
			return -ENAMETOOLONG;
		memcpy(out, task->cwd, clen + 1);
		olen = clen;
		p = in;
	}

	while (*p) {
		const char *s;
		size_t len, need;

		while (*p == '/')
			p++;
		if (!*p)
			break;
		s = p;
		while (*p && *p != '/')
			p++;
		len = (size_t)(p - s);
		if (len == 1 && s[0] == '.')
			continue;
		if (len == 2 && s[0] == '.' && s[1] == '.') {
			while (olen > 1) {
				olen--;
				if (out[olen] == '/') {
					if (!olen) {
						out[1] = '\0';
						olen = 1;
					} else {
						out[olen] = '\0';
					}
					break;
				}
			}
			continue;
		}
		if (len > NAME_MAX)
			return -ENAMETOOLONG;
		need = olen + (olen > 1 ? 1 : 0) + len + 1;
		if (need > size)
			return -ENAMETOOLONG;
		if (olen > 1)
			out[olen++] = '/';
		memcpy(out + olen, s, len);
		olen += len;
		out[olen] = '\0';
	}
	if (olen > 1 && out[olen - 1] == '/')
		out[--olen] = '\0';
	if (!olen) {
		out[0] = '/';
		out[1] = '\0';
	}
	return 0;
}

static int copy_normalized_path(struct task *task, u64 addr, char *out,
				size_t size)
{
	char raw[PATH_MAX];
	int ret;

	ret = copy_user_path(addr, raw, sizeof(raw));
	if (ret < 0)
		return ret;
	return normalize_path(task, raw, out, size);
}

static long sys_time(u64 addr)
{
	struct rtc_time now;
	struct user_time_block block;
	u64 cr3 = read_cr3();

	if (!user_range_mapped(cr3, addr, sizeof(block)))
		return -EFAULT;
	if (rtc_read(&now) < 0)
		return -EIO;
	memset(&block, 0, sizeof(block));
	block.year = now.year;
	block.month = now.month;
	block.day = now.day;
	block.hour = now.hour;
	block.minute = now.min;
	block.second = now.sec;
	memcpy((void *)(uintptr_t)addr, &block, sizeof(block));
	return 0;
}

static s64 days_from_civil(int y, unsigned int m, unsigned int d)
{
	int era;
	unsigned int yoe;
	int doy;
	unsigned int doe;

	y -= m <= 2;
	era = (y >= 0 ? y : y - 399) / 400;
	yoe = (unsigned int)(y - era * 400);
	doy = (153 * ((int)m + (m > 2 ? -3 : 9)) + 2) / 5 + (int)d - 1;
	doe = yoe * 365u + yoe / 4u - yoe / 100u + (unsigned int)doy;
	return (s64)era * 146097 + (s64)doe - 719468;
}

static long sys_clock_gettime(struct task *task, u64 clock, u64 addr)
{
	struct ironos_timespec ts;
	u64 cr3 = read_cr3();

	if (clock == IRONOS_CLOCK_REALTIME) {
		struct rtc_time now;
		s64 days;

		if (rtc_read(&now) < 0)
			return -EIO;
		days = days_from_civil(now.year, now.month, now.day);
		ts.tv_sec = days * 86400 + (s64)now.hour * 3600 +
			    (s64)now.min * 60 + now.sec;
		ts.tv_nsec = (s64)(get_jiffies() % 1000) * 1000000LL;
	} else if (clock == IRONOS_CLOCK_MONOTONIC) {
		u64 j = get_jiffies();

		ts.tv_sec = (s64)(j / 1000);
		ts.tv_nsec = (s64)(j % 1000) * 1000000LL;
	} else {
		return -EINVAL;
	}
	(void)task;
	if (!user_range_writable(cr3, addr, sizeof(ts)))
		return -EFAULT;
	memcpy((void *)(uintptr_t)addr, &ts, sizeof(ts));
	return 0;
}

static long sys_getrandom(struct task *task, u64 addr, u64 len, u64 flags)
{
	u8 buf[256];
	u64 cr3 = read_cr3();
	u64 done = 0;

	(void)task;
	if (flags)
		return -EINVAL;
	if (len > (1ULL << 20))
		len = 1ULL << 20;
	while (done < len) {
		size_t chunk = (size_t)(len - done);

		if (chunk > sizeof(buf))
			chunk = sizeof(buf);
		if (!user_range_writable(cr3, addr + done, chunk))
			return done ? (long)done : -EFAULT;
		random_bytes(buf, chunk);
		memcpy((void *)(uintptr_t)(addr + done), buf, chunk);
		done += chunk;
	}
	return (long)done;
}

static void do_syscall_inner(struct pt_regs *regs)
{
	struct task *task = task_current();

	if (!task) {
		regs->rax = (u64)-1;
		return;
	}

	switch (regs->rax) {
	case SYS_EXIT:
		task_exit_code((u32)regs->rdi);
		return;
	case SYS_EXIT_GROUP:
		task_exit_group((u32)regs->rdi);
		return;

	case SYS_WRITE: {
		const char *buf = (const char *)(uintptr_t)regs->rdi;
		u64 len = regs->rsi;
		u64 addr = (u64)(uintptr_t)buf;
		u64 i = 0;
		char *kbuf = task->io_buf;
		u64 user_cr3 = read_cr3();

		if (!kbuf) {
			regs->rax = (u64)-1;
			return;
		}
		if (task->stdio.out_inode) {
			long n;

			if (!user_range_mapped_limit(user_cr3, addr, len,
						     USER_COPY_MAX)) {
				regs->rax = (u64)-1;
				return;
			}
			n = (long)vfs_write(task->stdio.out_inode,
					    (const void *)(uintptr_t)addr,
					    (size_t)len, task->stdio.out_pos);
			if (n < 0) {
				regs->rax = (u64)n;
				return;
			}
			task->stdio.out_pos += (u64)n;
			regs->rax = (u64)n;
			return;
		}
		if (task->stdio.stdout_pipe) {
			while (i < len) {
				u64 chunk = len - i;
				long n;

				if (chunk > USER_IO_MAX)
					chunk = USER_IO_MAX;
				if (!user_range_mapped(user_cr3, addr + i,
						       chunk)) {
					regs->rax = (u64)(i ? i : (u64)-1);
					return;
				}
				memcpy(kbuf, buf + i, (size_t)chunk);
				n = pipe_write(task->stdio.stdout_pipe, kbuf,
					       (u32)chunk);
				if (n < 0) {
					regs->rax = (u64)(i ? (long)i : n);
					return;
				}
				if (!n)
					break;
				i += (u64)n;
			}
			regs->rax = i;
			return;
		}
		while (i < len) {
			u64 chunk = len - i;

			if (chunk > USER_IO_MAX)
				chunk = USER_IO_MAX;
			if (!user_range_mapped(user_cr3, addr + i, chunk)) {
				regs->rax = (u64)-1;
				return;
			}
			memcpy(kbuf, buf + i, (size_t)chunk);
			console_write(kbuf, (size_t)chunk);
			i += chunk;
		}
		regs->rax = len;
		return;
	}

	case SYS_GETPID:
		regs->rax = task->tgid;
		return;

	case SYS_GETTID:
		regs->rax = task->pid;
		return;

	case SYS_SLEEP:
		task_sleep_ms((u32)regs->rdi);
		regs->rax = 0;
		return;

	case SYS_TIME:
		regs->rax = (u64)sys_time(regs->rdi);
		return;

	case SYS_UPTIME:
		regs->rax = get_jiffies();
		return;

	case SYS_MEM_ALLOC:
		regs->rax = user_mem_alloc(regs->rdi);
		return;

	case SYS_FILE_OPEN:
		regs->rax = (u64)sys_file_open(task, regs->rdi, regs->rsi);
		return;

	case SYS_FILE_READ:
		regs->rax = (u64)sys_file_read(task, regs->rdi, regs->rsi,
					       regs->rdx);
		return;

	case SYS_FILE_WRITE:
		regs->rax = (u64)sys_file_write(task, regs->rdi, regs->rsi,
						regs->rdx);
		return;

	case SYS_FILE_CLOSE:
		regs->rax = (u64)sys_file_close(task, regs->rdi);
		return;

	case SYS_FILE_SEEK:
		regs->rax = (u64)sys_file_seek(task, regs->rdi, (s64)regs->rsi,
					       regs->rdx);
		return;

	case SYS_UNLINK:
		regs->rax = (u64)sys_unlink(task, regs->rdi);
		return;

	case SYS_MKDIR:
		regs->rax = (u64)sys_mkdir(task, regs->rdi);
		return;

	case SYS_STAT:
		regs->rax = (u64)sys_stat(task, regs->rdi, regs->rsi);
		return;

	case SYS_READDIR:
		regs->rax = (u64)sys_readdir(task, regs->rdi, regs->rsi,
					     regs->rdx, regs->r10);
		return;

	case SYS_SPAWN:
		regs->rax = (u64)sys_spawn(task, regs->rdi, regs->rsi);
		return;

	case SYS_CHDIR:
		regs->rax = (u64)sys_chdir(task, regs->rdi);
		return;

	case SYS_GETCWD:
		regs->rax = (u64)sys_getcwd(task, regs->rdi, regs->rsi);
		return;

	case SYS_RENAME:
		regs->rax = (u64)sys_rename(task, regs->rdi, regs->rsi);
		return;

	case SYS_WAIT: {
		u32 code = 0;
		long pid = task_wait_child((u32)regs->rdi, &code);
		u64 cr3 = read_cr3();

		if (pid < 0) {
			regs->rax = (u64)pid;
			return;
		}
		if (regs->rsi) {
			if (!user_range_mapped(cr3, regs->rsi, sizeof(code)))
				pid = -EFAULT;
			else
				memcpy((void *)(uintptr_t)regs->rsi, &code,
				       sizeof(code));
		}
		regs->rax = (u64)pid;
		return;
	}

	case SYS_REDIRECT:
		regs->rax = (u64)sys_redirect(task, regs->rdi, regs->rsi);
		return;

	case SYS_RMDIR:
		regs->rax = (u64)sys_rmdir(task, regs->rdi);
		return;

	case SYS_PIPE:
		regs->rax = (u64)sys_pipe(task, regs->rdi);
		return;

	case SYS_DUP2:
		regs->rax = (u64)sys_dup2(task, regs->rdi, regs->rsi);
		return;

	case SYS_DUP:
		regs->rax = (u64)sys_dup(task, regs->rdi);
		return;

	case SYS_FSTAT:
		regs->rax = (u64)sys_fstat(task, regs->rdi, regs->rsi);
		return;

	case SYS_MMAP:
		regs->rax = (u64)sys_mmap(regs->rdi, regs->rsi,
					 regs->rdx, regs->r10);
		return;

	case SYS_PROCS:
		regs->rax = (u64)sys_procs(task, regs->rdi, regs->rsi);
		return;

	case SYS_KILL:
		regs->rax = (u64)sys_kill(task, regs->rdi, regs->rsi);
		return;

	case SYS_TKILL:
		regs->rax = (u64)sys_tkill(task, regs->rdi, regs->rsi);
		return;

	case SYS_CONSOLE_READ:
		regs->rax = (u64)sys_console_read(task, regs->rdi, regs->rsi);
		return;

	case SYS_MMAP_FILE:
		regs->rax = (u64)sys_mmap_file(task, regs->rdi, regs->rsi,
					       regs->rdx, regs->r10);
		return;

	case SYS_MSYNC_FILE:
		regs->rax = (u64)sys_msync_file(task, regs->rdi, regs->rsi,
						regs->rdx, regs->r10);
		return;

	case SYS_SHM_OPEN:
		regs->rax = (u64)shm_open((u32)regs->rdi, (u32)regs->rsi);
		return;

	case SYS_SHM_MAP:
		regs->rax = shm_map((int)regs->rdi, (u32)regs->rsi);
		return;

	case SYS_SIGACTION:
		regs->rax = (u64)sys_sigaction(task, regs->rdi, regs->rsi,
					       regs->rdx);
		return;

	case SYS_RT_SIGACTION:
		regs->rax = (u64)sys_rt_sigaction(task, regs->rdi, regs->rsi,
						  regs->rdx, regs->r10);
		return;

	case SYS_SIGRETURN:
		if (task_sigreturn(task, regs) < 0)
			regs->rax = (u64)-EINVAL;
		return;

	case SYS_SIGPROCMASK:
		regs->rax = (u64)sys_sigprocmask(task, regs->rdi, regs->rsi,
						  regs->rdx);
		return;

	case SYS_SIGALTSTACK:
		regs->rax = (u64)sys_sigaltstack(task, regs->rdi, regs->rsi);
		return;

	case SYS_CLOCK_GETTIME:
		regs->rax = (u64)sys_clock_gettime(task, regs->rdi, regs->rsi);
		return;

	case SYS_GETRANDOM:
		regs->rax = (u64)sys_getrandom(task, regs->rdi, regs->rsi,
					       regs->rdx);
		return;

	case SYS_TTY_SET_FG:
		regs->rax = (u64)sys_tty_set_fg(regs->rdi);
		return;
	case SYS_TTY_FEED:
		regs->rax = (u64)sys_tty_feed(regs->rdi);
		return;
	case SYS_TTY_ENABLE:
		regs->rax = (u64)sys_tty_enable(regs->rdi);
		return;
	case SYS_INPUT_POLL:
		regs->rax = (u64)sys_input_poll(regs->rdi, regs->rsi);
		return;
	case SYS_INPUT_INJECT:
		regs->rax = (u64)sys_input_inject(task, regs->rdi);
		return;
	case SYS_DISPLAY_INFO:
		regs->rax = (u64)sys_display_info(regs->rdi);
		return;
	case SYS_DISPLAY_MAP:
		regs->rax = (u64)sys_display_map();
		return;
	case SYS_AUTH_STATUS:
		regs->rax = (u64)sys_auth_status();
		return;
	case SYS_AUTH_ROOT_SETUP:
		regs->rax = (u64)sys_auth_root_setup(regs->rdi);
		return;
	case SYS_AUTH_LOGIN:
		regs->rax = (u64)sys_auth_login(regs->rdi, regs->rsi);
		return;
	case SYS_AUTH_WHOAMI:
		regs->rax = (u64)sys_auth_whoami(regs->rdi, regs->rsi);
		return;
	case SYS_AUTH_VERIFY_CURRENT:
		regs->rax = (u64)sys_auth_verify_current(regs->rdi);
		return;
	case SYS_AUTH_ADD_USER:
		regs->rax = (u64)sys_auth_add_user(regs->rdi, regs->rsi);
		return;
	case SYS_AUTH_DEL_USER:
		regs->rax = (u64)sys_auth_del_user(regs->rdi);
		return;
	case SYS_AUTH_PASSWD:
		regs->rax = (u64)sys_auth_passwd(regs->rdi, regs->rsi,
						 regs->rdx);
		return;
	case SYS_AUTH_ESCALATE:
		regs->rax = (u64)sys_auth_escalate(regs->rdi);
		return;
	case SYS_GETCRED:
		regs->rax = (u64)sys_getcred(regs->rdi);
		return;
	case SYS_SETCRED:
		regs->rax = (u64)sys_setcred(regs->rdi);
		return;
	case SYS_UMASK:
		regs->rax = (u64)sys_umask(task, regs->rdi);
		return;
	case SYS_CHMOD:
		regs->rax = (u64)sys_chmod(task, regs->rdi, regs->rsi);
		return;
	case SYS_CHOWN:
		regs->rax = (u64)sys_chown(task, regs->rdi, regs->rsi,
					   regs->rdx);
		return;
	case SYS_SETLABEL:
		regs->rax = (u64)sys_setlabel(task, regs->rdi, regs->rsi);
		return;
	case SYS_POWER:
		regs->rax = (u64)sys_power(task, regs->rdi);
		return;
	case SYS_SYSINFO:
		regs->rax = (u64)sys_sysinfo(task, regs->rdi, regs->rsi,
					     regs->rdx, regs->r10);
		return;
	case SYS_NET_CMD:
		regs->rax = (u64)sys_net_cmd(task, regs->rdi, regs->rsi,
					     regs->rdx, regs->r10);
		return;
	case SYS_HDA_CMD:
		regs->rax = (u64)sys_hda_cmd(regs->rdi, regs->rsi);
		return;
	case SYS_SYSCTL:
		regs->rax = (u64)sys_sysctl(task, regs->rdi, regs->rsi,
					    regs->rdx, regs->r10);
		return;
	case SYS_FTRUNCATE:
		regs->rax = (u64)sys_ftruncate(task, regs->rdi, regs->rsi);
		return;
	case SYS_NET_CONNECT:
		regs->rax = (u64)sys_net_connect(regs->rdi, regs->rsi, regs->rdx);
		return;
	case SYS_NET_SEND:
		regs->rax = (u64)sys_net_send(task, regs->rdi, regs->rsi,
					      regs->rdx);
		return;
	case SYS_NET_RECV:
		regs->rax = (u64)sys_net_recv(task, regs->rdi, regs->rsi,
					      regs->rdx, regs->r10);
		return;
	case SYS_NET_POLL:
		regs->rax = (u64)sys_net_poll(regs->rdi);
		return;
	case SYS_FILE_POLL:
		regs->rax = (u64)sys_file_poll(task, regs->rdi);
		return;
	case SYS_NET_CLOSE:
		regs->rax = (u64)sys_net_close(regs->rdi);
		return;
	case SYS_NET_SHUTDOWN:
		regs->rax = (u64)sys_net_shutdown(regs->rdi, regs->rsi);
		return;

	case SYS_NET_UDP_SOCKET:
		regs->rax = (u64)sys_net_udp_socket();
		return;

	case SYS_NET_UDP_BIND:
		regs->rax = (u64)sys_net_udp_bind(regs->rdi, regs->rsi);
		return;

	case SYS_NET_UDP_SENDTO:
		regs->rax = (u64)sys_net_udp_sendto(task, regs->rdi, regs->rsi,
						    regs->rdx, regs->rcx,
						    regs->r8);
		return;

	case SYS_NET_UDP_RECVFROM:
		regs->rax = (u64)sys_net_udp_recvfrom(task, regs->rdi,
						      regs->rsi, regs->rdx,
						      regs->rcx, regs->r8);
		return;

	case SYS_NET_UDP_POLL:
		regs->rax = (u64)sys_net_udp_poll(regs->rdi);
		return;

	case SYS_NET_UDP_CLOSE:
		regs->rax = (u64)sys_net_udp_close(regs->rdi);
		return;

	case SYS_NET_UDP_LOCAL_PORT:
		regs->rax = (u64)sys_net_udp_local_port(regs->rdi);
		return;

	case SYS_FILE_LOCK_QUERY:
		regs->rax = (u64)sys_file_lock_query(task, regs->rdi,
						     regs->rsi);
		return;

	case SYS_MADVISE:
		regs->rax = (u64)user_mem_advise(regs->rdi, regs->rsi,
						 (int)regs->rdx);
		return;

	case SYS_READLINK:
		regs->rax = (u64)sys_readlink(task, regs->rdi, regs->rsi,
					      regs->rdx);
		return;

	case SYS_MMAP_FILE_AT:
		regs->rax = (u64)sys_mmap_file_at(task, regs->rdi, regs->rsi,
						  regs->rdx, regs->r10);
		return;

	case SYS_GETCPU:
		regs->rax = (u64)smp_cpu_index();
		return;

	case SYS_UNIX_LISTEN:
		regs->rax = (u64)sys_unix_listen(task, regs->rdi, regs->rsi);
		return;

	case SYS_UNIX_CONNECT:
		regs->rax = (u64)sys_unix_connect(task, regs->rdi,
						  regs->rsi);
		return;

	case SYS_UNIX_ACCEPT:
		regs->rax = (u64)sys_unix_accept(task, regs->rdi,
						 regs->rsi);
		return;

	case SYS_UNIX_LISTENER_POLL:
		regs->rax = (u64)unix_listener_poll((long)regs->rdi);
		return;

	case SYS_UNIX_LISTENER_CLOSE:
		regs->rax = (u64)unix_listener_close((long)regs->rdi);
		return;

	case SYS_EXIT_FUTEX:
		sys_exit_futex(task, regs->rdi, regs->rsi);

	case SYS_GET_AFFINITY:
		regs->rax = (u64)sys_get_affinity(regs->rdi, regs->rsi);
		return;

	case SYS_SET_AFFINITY:
		regs->rax = (u64)sys_set_affinity(regs->rdi, regs->rsi);
		return;

	case SYS_SYMLINK:
		regs->rax = (u64)sys_symlink(task, regs->rdi, regs->rsi);
		return;

	case SYS_LSTAT:
		regs->rax = (u64)sys_lstat(task, regs->rdi, regs->rsi);
		return;

	case SYS_NET_LISTEN:
		regs->rax = (u64)sys_net_listen(regs->rdi);
		return;

	case SYS_NET_ACCEPT:
		regs->rax = (u64)sys_net_accept(regs->rdi, regs->rsi);
		return;
	case SYS_NET_DNS:
		regs->rax = (u64)sys_net_dns(regs->rdi, regs->rsi);
		return;
	case SYS_DESKTOP_CMD:
		regs->rax = (u64)sys_desktop_cmd(task, regs->rdi, regs->rsi,
						 regs->rdx, regs->r10);
		return;
	case SYS_CONSOLE_POLL:
		regs->rax = (u64)sys_console_poll(task, regs->rdi, regs->rsi);
		return;
	case SYS_TRYWAIT:
		regs->rax = (u64)sys_trywait(regs->rdi, regs->rsi);
		return;
	case SYS_TTY_SET_LOGIN:
		regs->rax = (u64)sys_tty_set_login(regs->rdi);
		return;
	case SYS_INPUT_WAIT:
		regs->rax = (u64)sys_input_wait(regs->rdi, regs->rsi,
						regs->rdx);
		return;
	case SYS_SETNICE:
		regs->rax = (u64)sys_setnice((u32)regs->rdi,
					     (s64)regs->rsi);
		return;
	case SYS_CONSOLE_GEN:
		regs->rax = (u64)sys_console_generation();
		return;
	case SYS_FSYNC:
		regs->rax = (u64)sys_fsync(task, regs->rdi);
		return;
	case SYS_STATFS:
		regs->rax = (u64)sys_statfs(task, regs->rdi, regs->rsi);
		return;
	case SYS_SYNC:
		regs->rax = (u64)sys_sync();
		return;
	case SYS_CLIP_SET:
		regs->rax = (u64)sys_clip_set(task, regs->rdi, regs->rsi);
		return;
	case SYS_CLIP_GET:
		regs->rax = (u64)sys_clip_get(task, regs->rdi, regs->rsi);
		return;
	case SYS_NET_DNS6:
		regs->rax = (u64)sys_net_dns6(regs->rdi, regs->rsi);
		return;
	case SYS_FLOCK:
		regs->rax = (u64)sys_flock(task, regs->rdi, regs->rsi);
		return;
	case SYS_AUDIT:
		regs->rax = (u64)sys_audit(regs->rdi, regs->rsi, regs->rdx);
		return;
	case SYS_SPAWN_IO:
		regs->rax = (u64)sys_spawn_io(task, regs->rdi, regs->rsi,
					      regs->rdx);
		return;
	case SYS_SETTIME:
		regs->rax = (u64)sys_settime(task, regs->rdi);
		return;
	case SYS_MPROTECT:
		regs->rax = (u64)sys_mprotect(regs->rdi, regs->rsi,
					     regs->rdx);
		return;
	case SYS_MUNMAP:
		regs->rax = (u64)sys_munmap(regs->rdi, regs->rsi);
		return;
	case SYS_FUTEX:
		regs->rax = (u64)sys_futex(task, regs->rdi, regs->rsi,
					  regs->rdx, regs->r10);
		return;
	case SYS_SET_FS_BASE:
		if (regs->rdi &&
		    (regs->rdi < USER_CODE_BASE || regs->rdi >= USER_REGION_END ||
		     !user_range_mapped(task->cr3, regs->rdi, 1)))
			regs->rax = (u64)-EINVAL;
		else
			regs->rax = (u64)task_set_fs_base(regs->rdi);
		return;
	case SYS_GET_FS_BASE:
		regs->rax = task_get_fs_base();
		return;
	case SYS_THREAD_CREATE:
		regs->rax = (u64)user_thread_create(regs->rdi, regs->rsi,
						    regs->rdx, regs->r10);
		return;

	default:
		regs->rax = (u64)-1;
		return;
	}
}

void do_syscall(struct pt_regs *regs)
{
	struct task *task;

	do_syscall_inner(regs);
	task = task_current();
	if (task && (task->flags & TASK_FLAG_SIGNALED))
		task_exit_code(task->exit_code);
}
