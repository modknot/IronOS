/* SPDX-License-Identifier: GPL-2.0 */
#include "syscall-internal.h"

long sys_umask(struct task *task, u64 mask)
{
	if (mask != 0xffffffffULL && mask <= 0777)
		task->umask = (u16)mask;
	return (long)(task->umask & 0777);
}

long sys_chmod(struct task *task, u64 path_addr, u64 mode)
{
	char path[PATH_MAX];
	struct inode *inode;
	u64 cr3 = read_cr3();
	int ret;

	ret = copy_normalized_path(task, path_addr, path, sizeof(path));
	if (ret < 0)
		return ret;
	if (mode > 07777)
		return -EINVAL;
	inode = vfs_lookup_path(path, ramfs_root());
	ret = inode ? vfs_chmod(inode, (u16)mode) : -ENOENT;
	return ret;
}

long sys_chown(struct task *task, u64 path_addr, u64 uid, u64 gid)
{
	char path[PATH_MAX];
	struct inode *inode;
	u64 cr3 = read_cr3();
	int ret;

	ret = copy_normalized_path(task, path_addr, path, sizeof(path));
	if (ret < 0)
		return ret;
	inode = vfs_lookup_path(path, ramfs_root());
	if (!inode) {
		ret = -ENOENT;
	} else {
		if (gid > 0xffffffffULL)
			gid = inode->gid;
		ret = vfs_chown(inode, (u32)uid, (u32)gid);
	}
	return ret;
}

long sys_setlabel(struct task *task, u64 path_addr, u64 label_addr)
{
	char path[PATH_MAX];
	char label[64];
	struct inode *inode;
	u64 cr3 = read_cr3();
	int ret;

	ret = copy_normalized_path(task, path_addr, path, sizeof(path));
	if (ret < 0)
		return ret;
	ret = copy_user_path(label_addr, label, sizeof(label));
	if (ret < 0)
		return ret;
	inode = vfs_lookup_path(path, ramfs_root());
	ret = inode ? vfs_set_label(inode, label) : -ENOENT;
	return ret;
}

long sys_settime(struct task *task, u64 unix_seconds)
{
	if (!task || task->cred.uid != 0 || !security_has_cap(CAP_SYS_TIME))
		return -EPERM;
	if (unix_seconds < 946684800ULL || unix_seconds > 4102444800ULL)
		return -EINVAL;
	if (rtc_set_unix(unix_seconds) < 0)
		return -EIO;
	audit_log(AUDIT_POWER, 0, task->pid, 0, "clock set");
	return 0;
}

long sys_power(struct task *task, u64 how)
{
	if (task->cred.uid != 0)
		return -EPERM;
	audit_log(AUDIT_POWER, security_current_cred() ? security_current_cred()->uid : 0,
		  task_current()->pid, 0,
		  how == IRONOS_POWER_REBOOT ? "reboot" :"poweroff");
	if (how == IRONOS_POWER_REBOOT) {
		if (acpi_reboot() < 0)
			outb(0xfe, 0x64);
	} else if (how == IRONOS_POWER_OFF) {
		if (acpi_poweroff() < 0)
			outw(0x3400, 0x604);
	} else if (how == IRONOS_POWER_SLEEP) {
		acpi_s3_sleep();
	} else {
		return -EINVAL;
	}
	for (;;)
		__asm__ volatile("cli; hlt");
}

long sys_sysinfo(struct task *task, u64 op, u64 arg, u64 addr, u64 size)
{
	u64 cr3 = read_cr3();
	char *kbuf;
	long ret;

	(void)task;
	if (op == IRONOS_SYSINFO_SUMMARY) {
		struct ironos_sysinfo info;

		if (!user_range_mapped(cr3, addr, sizeof(info)))
			return -EFAULT;
		sysinfo_fill(&info);
		memcpy((void *)(uintptr_t)addr, &info, sizeof(info));
		return 0;
	}
	if (op == IRONOS_SYSINFO_CONSOLE_COUNT)
		return console_vt_count();
	if (op == IRONOS_SYSINFO_CONSOLE_LINE) {
		const char *line = console_vt_line((int)arg);
		size_t len;

		if (!size)
			return 0;
		len = strlen(line) + 1;
		if (len > size)
			len = (size_t)size;
		if (!user_range_mapped(cr3, addr, len))
			return -EFAULT;
		memcpy((void *)(uintptr_t)addr, line, len);
		((char *)(uintptr_t)addr)[len - 1] = '\0';
		return (long)(len - 1);
	}
	if (op != IRONOS_SYSINFO_TEXT)
		return -EINVAL;
	if (arg == IRONOS_SYSINFO_TXT_CRASH_CLEAR &&
	    !security_has_cap(CAP_SYS_ADMIN))
		return -EPERM;
	if (!addr || !size)
		return -EINVAL;
	if (size > IRONOS_SYSCTL_TEXT_MAX)
		size = IRONOS_SYSCTL_TEXT_MAX;
	if (!user_range_mapped(cr3, addr, 1))
		return -EFAULT;
	kbuf = kmalloc(IRONOS_SYSCTL_TEXT_MAX);
	if (!kbuf)
		return -ENOMEM;
	memset(kbuf, 0, IRONOS_SYSCTL_TEXT_MAX);
	ret = sysinfo_text(arg, 0, kbuf, (size_t)size);
	if (ret < 0) {
		kfree(kbuf);
		return ret;
	}
	if ((u64)ret > size)
		ret = (long)size;
	if (ret > 0) {
		if (!user_range_mapped(cr3, addr, (u64)ret)) {
			kfree(kbuf);
			return -EFAULT;
		}
		memcpy((void *)(uintptr_t)addr, kbuf, (size_t)ret);
	}
	kfree(kbuf);
	return ret;
}

static const char *netcmd_name(u64 op)
{
	switch (op) {
	case IRONOS_NETCMD_DHCP:
		return "dhcp";
	case IRONOS_NETCMD_PING:
		return "ping";
	case IRONOS_NETCMD_UDP:
		return "udp";
	case IRONOS_NETCMD_TCP:
		return "tcp";
	case IRONOS_NETCMD_DNS:
		return "dns";
	case IRONOS_NETCMD_ROUTE:
		return "route";
	case IRONOS_NETCMD_FW:
		return "fw";
	case IRONOS_NETCMD_TCPSTREAM:
		return "tcpstream";
	case IRONOS_NETCMD_NTP:
		return "ntp";
	default:
		return 0;
	}
}

static inline void net_wait_irq_on(void)
{
	__asm__ volatile("sti" ::: "memory");
}

static inline void net_wait_irq_off(void)
{
	__asm__ volatile("cli" ::: "memory");
}

long sys_net_cmd(struct task *task, u64 op, u64 in_addr, u64 out_addr,
			u64 outlen)
{
	char arg[512];
	char out[2048];
	const char *name = netcmd_name(op);
	u64 cr3 = read_cr3();
	int ret;
	size_t len;

	if (!name)
		return -EINVAL;
	arg[0] = '\0';
	if (in_addr && copy_user_path(in_addr, arg, sizeof(arg)) < 0)
		return -EFAULT;
	if ((!strcmp(name, "dhcp") ||
	     (!strcmp(name, "fw") && strncmp(arg, "list", 4) &&
	      strncmp(arg, "conn", 4))) &&
	    !security_has_cap(CAP_NET_ADMIN))
		return -EPERM;
	if (!strcmp(name, "ntp") && !security_has_cap(CAP_SYS_TIME))
		return -EPERM;
	(void)task;
	memset(out, 0, sizeof(out));
	if (outlen > sizeof(out))
		outlen = sizeof(out);
	net_wait_irq_on();
	ret = netcmd_dispatch(name, arg, out, (size_t)outlen);
	net_wait_irq_off();
	if (ret < 0)
		return ret;
	len = strlen(out);
	if (len && out_addr) {
		if (len + 1 > outlen)
			len = (size_t)outlen - 1;
		if (!user_range_mapped(cr3, out_addr, len + 1))
			return -EFAULT;
		memcpy((void *)(uintptr_t)out_addr, out, len);
		((char *)(uintptr_t)out_addr)[len] = '\0';
	}
	return 0;
}

long sys_hda_cmd(u64 op, u64 arg)
{
	u64 cr3 = read_cr3();
	long ret;

	if ((op == IRONOS_HDA_BEEP || op == IRONOS_HDA_SET_VOLUME) &&
	    !security_has_cap(CAP_SYS_ADMIN))
		return -EPERM;
	switch (op) {
	case IRONOS_HDA_INFO:
		hda_print();
		ret = 0;
		break;
	case IRONOS_HDA_BEEP:
		if (!hda_ready())
			ret = -ENODEV;
		else {
			if (arg > 5000)
				arg = 5000;
			ret = hda_beep((u32)arg);
		}
		break;
	case IRONOS_HDA_VOLUME:
		ret = hda_volume();
		break;
	case IRONOS_HDA_SET_VOLUME:
		ret = arg > 100 ? -EINVAL : hda_set_volume((int)arg);
		break;
	default:
		ret = -EINVAL;
		break;
	}
	return ret;
}

long sys_sysctl(struct task *task, u64 op, u64 in_addr, u64 out_addr,
		       u64 outlen)
{
	u64 cr3 = read_cr3();
	(void)out_addr;
	(void)outlen;

	if (op == IRONOS_SYSCTL_POLICY_STATUS)
		return security_policy_ready() ? 1 : 0;
	if (op == IRONOS_SYSCTL_SCHED_DEMO)
		return 0;
	if (op == IRONOS_SYSCTL_POLICY_LOAD) {
		static char policy_text[16384];
		static const char persistent_path[] = "/iron/cfg/ironos.policy";
		char path[PATH_MAX];
		struct inode *inode;
		struct inode *saved;
		ssize_t n;
		size_t length = 0;
		int ret;

		ret = copy_normalized_path(task, in_addr, path, sizeof(path));
		if (ret < 0)
			return ret;
		inode = vfs_lookup_path(path, ramfs_root());
		if (!inode || !S_ISREG(inode->mode)) {
			return -ENOENT;
		}
		while (length < sizeof(policy_text)) {
			n = vfs_read(inode, policy_text + length,
				     sizeof(policy_text) - length, length);
			if (n < 0) {
				return (long)n;
			}
			if (!n)
				break;
			length += (size_t)n;
		}
		if (length == sizeof(policy_text)) {
			return -E2BIG;
		}
		ret = security_load_policy(policy_text, length);
		if (ret < 0) {
			return ret;
		}
		saved = vfs_lookup_path(persistent_path, ramfs_root());
		if (!saved) {
			if (!vfs_lookup_path("/iron/cfg", ramfs_root()))
				(void)vfs_mkdir(ramfs_root(), "/iron/cfg");
			saved = vfs_create_file(ramfs_root(), persistent_path);
		}
		if (!saved || vfs_write(saved, policy_text, length, 0) !=
		    (ssize_t)length || vfs_truncate(saved, length) < 0 ||
		    vfs_chmod(saved, 0600) < 0 ||
		    vfs_set_label(saved, "system_conf_t") < 0) {
			return -EIO;
		}
		return 0;
	}
	if (op == 100) {
#ifdef IRONOS_CI_AUTOTERM
		return 1;
#else
		return 0;
#endif
	}
	return -EINVAL;
}

long sys_ftruncate(struct task *task, u64 handle, u64 length)
{
	struct task_file *file = file_handle(task, handle);
	long ret;

	if (!file || file->pipe || !file->inode)
		return -EBADF;
	if (!(file->flags & OPEN_WRITE))
		return -EBADF;
	ret = vfs_truncate(file->inode, length);
	if (ret < 0)
		return ret;
	if (task_file_pos_get(file) > length)
		task_file_pos_set(file, length);
	return 0;
}

long sys_net_connect(u64 ip, u64 port, u64 timeout)
{
	u64 cr3 = read_cr3();
	long ret;

	net_wait_irq_on();
	ret = net_tcp_open((u32)ip, (u16)port, (u32)timeout);
	net_wait_irq_off();
	return ret;
}

long sys_net_listen(u64 port)
{
	long ret;

	if (!port || port > 65535)
		return -EINVAL;
	net_wait_irq_on();
	ret = net_tcp_listen((u16)port);
	net_wait_irq_off();
	return ret;
}

long sys_net_accept(u64 fd, u64 timeout)
{
	long ret;

	net_wait_irq_on();
	ret = net_tcp_accept((int)fd, (u32)timeout);
	net_wait_irq_off();
	return ret;
}

long sys_net_send(struct task *task, u64 fd, u64 addr, u64 len)
{
	u64 cr3 = read_cr3();
	u64 done = 0;
	char *kbuf = task->io_buf;

	if (!kbuf)
		return -EIO;
	while (done < len) {
		u64 chunk = len - done;
		long n;

		if (chunk > USER_IO_MAX)
			chunk = USER_IO_MAX;
		if (!user_range_mapped(cr3, addr + done, chunk))
			return done ? (long)done : -EFAULT;
		memcpy(kbuf, (const void *)(uintptr_t)(addr + done), (size_t)chunk);
		net_wait_irq_on();
		n = net_tcp_send((int)fd, kbuf, (u32)chunk);
		net_wait_irq_off();
		if (n < 0)
			return done ? (long)done : n;
		done += chunk;
	}
	return (long)done;
}

long sys_net_recv(struct task *task, u64 fd, u64 addr, u64 len,
			 u64 timeout)
{
	u64 cr3 = read_cr3();
	char *kbuf = task->io_buf;
	u64 chunk;
	long n;

	if (!kbuf)
		return -EIO;
	if (!len)
		return 0;
	chunk = len > USER_IO_MAX ? USER_IO_MAX : len;
	if (!user_range_mapped(cr3, addr, chunk))
		return -EFAULT;
	net_wait_irq_on();
	n = net_tcp_recv((int)fd, kbuf, (u32)chunk, (u32)timeout);
	net_wait_irq_off();
	if (n > 0)
		memcpy((void *)(uintptr_t)addr, kbuf, (size_t)n);
	return n;
}

long sys_audit(u64 op, u64 addr, u64 cap)
{
	char *buf;
	u64 cr3 = read_cr3();
	int n;

	if ((op & 1) && !security_has_cap(CAP_SYS_ADMIN))
		return -EPERM;
	if (op & 1)
		audit_clear();
	buf = kmalloc(4096);
	if (!buf)
		return -ENOMEM;
	n = audit_format(buf, 4096);
	if (addr && cap) {
		size_t len = (size_t)n;

		if (len > cap)
			len = (size_t)cap;
		if (!user_range_mapped(cr3, addr, len)) {
			kfree(buf);
			return -EFAULT;
		}
		memcpy((void *)(uintptr_t)addr, buf, len);
	}
	kfree(buf);
	return n;
}

long sys_flock(struct task *task, u64 handle, u64 op)
{
	struct task_file *file = file_handle(task, handle);

	if (!file || !file->inode)
		return -EBADF;
	return vfs_lock_file(file->inode, task->tgid, (int)op);
}

long sys_file_lock_query(struct task *task, u64 handle, u64 type)
{
	struct task_file *file = file_handle(task, handle);
	u32 holder = 0;
	int conflict;

	if (!file || !file->inode)
		return -EBADF;
	if (type != VFS_LOCK_SH && type != VFS_LOCK_EX)
		return -EINVAL;
	conflict = vfs_lock_query(file->inode, task->tgid, (int)type,
				  &holder);
	if (conflict < 0)
		return conflict;
	if (!conflict)
		return 0;
	return ((long)holder << 8) | conflict;
}

long sys_file_poll(struct task *task, u64 handle)
{
	struct task_file *file = file_handle(task, handle);

	if (!file)
		return -EBADF;
	if (file->pipe)
		return pipe_poll(file->pipe);
	if (file->inode)
		return 3;
	return -EBADF;
}

long sys_net_poll(u64 fd)
{
	long ret;

	net_wait_irq_on();
	net_poll();
	ret = net_tcp_poll((int)fd);
	net_wait_irq_off();
	return ret;
}

long sys_net_shutdown(u64 fd, u64 how)
{
	long ret;

	if (how > 2)
		return -EINVAL;
	net_wait_irq_on();
	ret = net_tcp_shutdown((int)fd, (int)how);
	net_wait_irq_off();
	return ret < 0 ? -ENOTCONN : 0;
}

long sys_net_close(u64 fd)
{
	u64 cr3 = read_cr3();

	net_wait_irq_on();
	net_tcp_close((int)fd);
	net_wait_irq_off();
	return 0;
}

long sys_net_udp_socket(void)
{
	long ret;

	net_wait_irq_on();
	ret = net_udp_socket();
	net_wait_irq_off();
	return ret;
}

long sys_net_udp_bind(u64 id, u64 port)
{
	long ret;

	if (port > 65535)
		return -EINVAL;
	net_wait_irq_on();
	ret = net_udp_bind_socket((int)id, (u16)port);
	net_wait_irq_off();
	return ret;
}

long sys_net_udp_sendto(struct task *task, u64 id, u64 ip, u64 port,
			       u64 addr, u64 len)
{
	u64 cr3 = read_cr3();
	char *kbuf = task->io_buf;
	long ret;

	if (!kbuf)
		return -EIO;
	if (!port || port > 65535 || len > NET_MTU - 20 - 8)
		return -EINVAL;
	if (len && !user_range_mapped(cr3, addr, len))
		return -EFAULT;
	if (len)
		memcpy(kbuf, (const void *)(uintptr_t)addr, (size_t)len);
	net_wait_irq_on();
	ret = net_udp_send_socket((int)id, (u32)ip, (u16)port, kbuf, (u32)len);
	net_wait_irq_off();
	return ret < 0 ? ret : (long)len;
}

long sys_net_udp_recvfrom(struct task *task, u64 id, u64 addr,
				 u64 len, u64 timeout, u64 out_addr)
{
	u64 cr3 = read_cr3();
	char *kbuf = task->io_buf;
	u32 src_ip = 0;
	u16 src_port = 0;
	long ret;

	if (!kbuf)
		return -EIO;
	if (len > USER_IO_MAX)
		len = USER_IO_MAX;
	if (len && !user_range_mapped(cr3, addr, len))
		return -EFAULT;
	if (out_addr && !user_range_writable(cr3, out_addr, 8))
		return -EFAULT;
	net_wait_irq_on();
	ret = net_udp_recv_socket((int)id, &src_ip, &src_port, kbuf,
				  (u32)len, (u32)timeout);
	net_wait_irq_off();
	if (ret < 0)
		return ret;
	if (ret)
		memcpy((void *)(uintptr_t)addr, kbuf, (size_t)ret);
	if (out_addr) {
		u32 out[2] = { src_ip, src_port };

		memcpy((void *)(uintptr_t)out_addr, out, sizeof(out));
	}
	return ret;
}

long sys_net_udp_poll(u64 id)
{
	long ret;

	net_wait_irq_on();
	ret = net_udp_poll_socket((int)id);
	net_wait_irq_off();
	return ret;
}

long sys_net_udp_close(u64 id)
{
	net_wait_irq_on();
	net_udp_close_socket((int)id);
	net_wait_irq_off();
	return 0;
}

long sys_net_udp_local_port(u64 id)
{
	long ret;

	net_wait_irq_on();
	ret = net_udp_local_port_socket((int)id);
	net_wait_irq_off();
	return ret;
}

long sys_net_dns(u64 host_addr, u64 out_addr)
{
	char host[256];
	u32 ip = 0;
	u64 cr3 = read_cr3();
	int ret;

	if (copy_user_path(host_addr, host, sizeof(host)) < 0)
		return -EFAULT;
	if (!user_range_mapped(cr3, out_addr, sizeof(ip)))
		return -EFAULT;
	net_wait_irq_on();
	ret = net_dns_lookup(host, &ip, 3000);
	net_wait_irq_off();
	if (ret < 0)
		return ret;
	memcpy((void *)(uintptr_t)out_addr, &ip, sizeof(ip));
	return 0;
}

long sys_net_dns6(u64 host_addr, u64 out_addr)
{
	char host[256];
	u8 addr6[16];
	u64 cr3 = read_cr3();
	int ret;

	if (copy_user_path(host_addr, host, sizeof(host)) < 0)
		return -EFAULT;
	if (!user_range_mapped(cr3, out_addr, 16))
		return -EFAULT;
	net_wait_irq_on();
	ret = net_dns_lookup6(host, addr6, 3000);
	net_wait_irq_off();
	if (ret < 0)
		return ret;
	memcpy((void *)(uintptr_t)out_addr, addr6, 16);
	return 0;
}
