/* SPDX-License-Identifier: GPL-2.0 */
#include <kernel/boottime.h>
#include <kernel/errno.h>
#include <kernel/fs.h>
#include <kernel/initramfs.h>
#include <kernel/mm.h>
#include <kernel/printk.h>
#include <kernel/proc.h>
#include <kernel/procfs.h>
#include <kernel/sched.h>
#include <kernel/security.h>
#include <kernel/smp.h>
#include <kernel/string.h>
#include <kernel/timer.h>
#include <ironos/version.h>

#define PROC_BUF_SIZE 16384

enum proc_file_kind {
	PF_MEMINFO = 1,
	PF_CPUINFO,
	PF_VERSION,
	PF_STAT,
	PF_UPTIME,
	PF_SELF_STATUS,
	PF_SELF_MAPS,
	PF_SELF_STAT,
	PF_SELF_CMDLINE,
	PF_SELF_COMM,
	PF_SELF_EXE,
};

static struct inode proc_root_inode;
static struct inode proc_self_inode;
static struct inode proc_meminfo_inode;
static struct inode proc_cpuinfo_inode;
static struct inode proc_version_inode;
static struct inode proc_stat_inode;
static struct inode proc_uptime_inode;
static struct inode proc_self_status_inode;
static struct inode proc_self_maps_inode;
static struct inode proc_self_stat_inode;
static struct inode proc_self_cmdline_inode;
static struct inode proc_self_comm_inode;
static struct inode proc_self_exe_inode;

static struct inode_ops proc_dir_ops;
static struct inode_ops proc_file_ops;

static void proc_init_inode(struct inode *inode, u64 ino, u16 mode,
			    const struct inode_ops *ops, void *private)
{
	memset(inode, 0, sizeof(*inode));
	inode->ino = ino;
	inode->mode = mode;
	inode->ops = ops;
	inode->private = private;
}

static struct inode *proc_dir_lookup(struct inode *dir, const char *name)
{
	if (dir == &proc_root_inode) {
		if (!strcmp(name, "self"))
			return &proc_self_inode;
		if (!strcmp(name, "meminfo"))
			return &proc_meminfo_inode;
		if (!strcmp(name, "cpuinfo"))
			return &proc_cpuinfo_inode;
		if (!strcmp(name, "version"))
			return &proc_version_inode;
		if (!strcmp(name, "stat"))
			return &proc_stat_inode;
		if (!strcmp(name, "uptime"))
			return &proc_uptime_inode;
		return 0;
	}
	if (dir == &proc_self_inode) {
		if (!strcmp(name, "status"))
			return &proc_self_status_inode;
		if (!strcmp(name, "maps"))
			return &proc_self_maps_inode;
		if (!strcmp(name, "stat"))
			return &proc_self_stat_inode;
		if (!strcmp(name, "cmdline"))
			return &proc_self_cmdline_inode;
		if (!strcmp(name, "comm"))
			return &proc_self_comm_inode;
		if (!strcmp(name, "exe"))
			return &proc_self_exe_inode;
	}
	return 0;
}

static int proc_dir_readdir(struct inode *dir,
			    int (*cb)(const char *name, void *arg), void *arg)
{
	static const char *const root_entries[] = {
		"self", "meminfo", "cpuinfo", "version", "stat", "uptime",
	};
	static const char *const self_entries[] = {
		"status", "maps", "stat", "cmdline", "comm", "exe",
	};
	const char *const *entries = 0;
	size_t count = 0;
	size_t i;
	int ret;

	if (dir == &proc_root_inode) {
		entries = root_entries;
		count = sizeof(root_entries) / sizeof(root_entries[0]);
	} else if (dir == &proc_self_inode) {
		entries = self_entries;
		count = sizeof(self_entries) / sizeof(self_entries[0]);
	} else {
		return -EINVAL;
	}
	for (i = 0; i < count; i++) {
		ret = cb(entries[i], arg);
		if (ret)
			return ret;
	}
	return 0;
}

static void proc_add(char *buf, size_t size, size_t *off, const char *fmt, ...)
{
	va_list args;
	int n;

	if (*off >= size)
		return;
	va_start(args, fmt);
	n = vsnprintf(buf + *off, size - *off, fmt, args);
	va_end(args);
	if (n < 0)
		return;
	if ((size_t)n >= size - *off) {
		*off = size - 1;
		return;
	}
	*off += (size_t)n;
}

static int proc_generate(enum proc_file_kind kind, char *buf, size_t size)
{
	size_t off = 0;
	struct task *task;

	if (!buf || !size)
		return 0;
	switch (kind) {
	case PF_MEMINFO: {
		u64 total = total_memory_bytes() >> 10;
		u64 free = free_memory_bytes() >> 10;

		proc_add(buf, size, &off,
			 "MemTotal:       %llu kB\n"
			 "MemFree:        %llu kB\n"
			 "MemAvailable:   %llu kB\n"
			 "Buffers:        0 kB\n"
			 "Cached:         0 kB\n"
			 "SwapTotal:      0 kB\n"
			 "SwapFree:       0 kB\n",
			 (unsigned long long)total,
			 (unsigned long long)free,
			 (unsigned long long)free);
		break;
	}
	case PF_CPUINFO: {
		int cpus = smp_cpu_count > 0 ? smp_cpu_count : 1;
		int i;

		for (i = 0; i < cpus; i++) {
			proc_add(buf, size, &off,
				 "processor\t: %d\n"
				 "vendor_id\t: GenuineIntel\n"
				 "cpu family\t: 6\n"
				 "model\t\t: 158\n"
				 "model name\t: IronOS Virtual CPU\n"
				 "cpu MHz\t\t: 2000.000\n"
				 "flags\t\t: fpu vme de pse tsc msr pae mce cx8 apic sep mtrr pge mca cmov pat pse36 mmx fxsr sse sse2 syscall nx lm\n\n",
				 i);
		}
		break;
	}
	case PF_VERSION:
		proc_add(buf, size, &off,
			 "IronOS version " IRONOS_VERSION " (x86_64) #1\n");
		break;
	case PF_STAT: {
		int cpus = smp_cpu_count > 0 ? smp_cpu_count : 1;
		unsigned int up = get_uptime_seconds();
		int i;

		proc_add(buf, size, &off, "cpu  %u 0 0 %u 0 0 0 0 0 0\n",
			 up * (unsigned int)cpus, up * (unsigned int)cpus);
		for (i = 0; i < cpus; i++)
			proc_add(buf, size, &off,
				 "cpu%d %u 0 0 %u 0 0 0 0 0 0\n", i, up, up);
		proc_add(buf, size, &off, "btime 0\nprocesses 0\n");
		break;
	}
	case PF_UPTIME: {
		unsigned int up = get_uptime_seconds();
		int cpus = smp_cpu_count > 0 ? smp_cpu_count : 1;

		proc_add(buf, size, &off, "%u.00 %u.00\n", up,
			 up * (unsigned int)cpus);
		break;
	}
	case PF_SELF_STATUS:
		task = task_current();
		if (!task)
			break;
		proc_add(buf, size, &off,
			 "Name:\t%s\n"
			 "State:\tR (running)\n"
			 "Tgid:\t%u\n"
			 "Pid:\t%u\n"
			 "PPid:\t%u\n"
			 "Uid:\t%u\t%u\t%u\t%u\n"
			 "Gid:\t%u\t%u\t%u\t%u\n"
			 "Threads:\t1\n"
			 "VmSize:\t%llu kB\n"
			 "VmRSS:\t%llu kB\n"
			 "CapEff:\t%llx\n",
			 task->name[0] ? task->name : "init",
			 task->tgid, task->pid,
			 task->parent_pid == TASK_PARENT_NONE ? 0 :
			 task->parent_pid,
			 task->cred.uid, task->cred.uid, task->cred.uid,
			 task->cred.uid,
			 task->cred.gid, task->cred.gid, task->cred.gid,
			 task->cred.gid,
			 (unsigned long long)user_image_resident_pages(task) *
				 (PAGE_SIZE >> 10),
			 (unsigned long long)user_image_resident_pages(task) *
				 (PAGE_SIZE >> 10),
			 (unsigned long long)task->cred.caps);
		break;
	case PF_SELF_MAPS:
		task = task_current();
		if (!task)
			break;
		proc_add(buf, size, &off, "%s",
			 ""); /* keep off at zero; maps writes the whole buffer */
		{
			int n = user_image_proc_maps(task, buf, size);

			if (n > 0)
				off = (size_t)n;
		}
		break;
	case PF_SELF_STAT:
		task = task_current();
		if (!task)
			break;
		proc_add(buf, size, &off,
			 "%u (%s) R %u 0 0 0 0 0 0 0 0 0 0 0 0 20 %d 1 0 0 %u 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0\n",
			 task->pid, task->name[0] ? task->name : "init",
			 task->parent_pid == TASK_PARENT_NONE ? 0 :
			 task->parent_pid,
			 (int)task->nice, get_uptime_seconds() * 100U);
		break;
	case PF_SELF_CMDLINE:
		task = task_current();
		if (!task)
			break;
		proc_add(buf, size, &off, "%s", task->name);
		if (off < size)
			buf[off++] = '\0';
		break;
	case PF_SELF_COMM:
		task = task_current();
		if (!task)
			break;
		proc_add(buf, size, &off, "%s\n",
			 task->name[0] ? task->name : "init");
		break;
	case PF_SELF_EXE:
		return 0;
	default:
		return -EINVAL;
	}
	if (off < size)
		buf[off] = '\0';
	return (int)off;
}

static ssize_t proc_file_read(struct inode *inode, void *buf, size_t count,
			      u64 pos)
{
	enum proc_file_kind kind = (enum proc_file_kind)(uintptr_t)inode->private;
	char *kbuf;
	int len;
	size_t n;

	if (!count)
		return 0;
	kbuf = kmalloc(PROC_BUF_SIZE);
	if (!kbuf)
		return -ENOMEM;
	len = proc_generate(kind, kbuf, PROC_BUF_SIZE);
	if (len < 0) {
		kfree(kbuf);
		return len;
	}
	if (pos >= (u64)len) {
		kfree(kbuf);
		return 0;
	}
	n = (size_t)len - (size_t)pos;
	if (n > count)
		n = count;
	memcpy(buf, kbuf + pos, n);
	kfree(kbuf);
	return (ssize_t)n;
}

static ssize_t proc_self_exe_readlink(struct inode *inode, char *buf,
				      size_t size)
{
	if ((enum proc_file_kind)(uintptr_t)inode->private != PF_SELF_EXE)
		return -EINVAL;
	return user_image_exec_path(task_current(), buf, size);
}

int procfs_init(void)
{
	if (vfs_lookup_path("/proc", ramfs_root()))
		return 0;
	proc_dir_ops.lookup = proc_dir_lookup;
	proc_dir_ops.readdir = proc_dir_readdir;
	proc_file_ops.read = proc_file_read;
	proc_file_ops.nocache = 1;
	proc_file_ops.readlink = proc_self_exe_readlink;

	proc_init_inode(&proc_root_inode, 0x1000, S_IFDIR | 0555,
			&proc_dir_ops, 0);
	proc_init_inode(&proc_self_inode, 0x1001, S_IFDIR | 0555,
			&proc_dir_ops, 0);
	proc_init_inode(&proc_meminfo_inode, 0x1002, S_IFREG | 0444,
			&proc_file_ops, (void *)(uintptr_t)PF_MEMINFO);
	proc_init_inode(&proc_cpuinfo_inode, 0x1003, S_IFREG | 0444,
			&proc_file_ops, (void *)(uintptr_t)PF_CPUINFO);
	proc_init_inode(&proc_version_inode, 0x1004, S_IFREG | 0444,
			&proc_file_ops, (void *)(uintptr_t)PF_VERSION);
	proc_init_inode(&proc_stat_inode, 0x1005, S_IFREG | 0444,
			&proc_file_ops, (void *)(uintptr_t)PF_STAT);
	proc_init_inode(&proc_uptime_inode, 0x1006, S_IFREG | 0444,
			&proc_file_ops, (void *)(uintptr_t)PF_UPTIME);
	proc_init_inode(&proc_self_status_inode, 0x1007, S_IFREG | 0444,
			&proc_file_ops, (void *)(uintptr_t)PF_SELF_STATUS);
	proc_init_inode(&proc_self_maps_inode, 0x1008, S_IFREG | 0444,
			&proc_file_ops, (void *)(uintptr_t)PF_SELF_MAPS);
	proc_init_inode(&proc_self_stat_inode, 0x1009, S_IFREG | 0444,
			&proc_file_ops, (void *)(uintptr_t)PF_SELF_STAT);
	proc_init_inode(&proc_self_cmdline_inode, 0x100a, S_IFREG | 0444,
			&proc_file_ops, (void *)(uintptr_t)PF_SELF_CMDLINE);
	proc_init_inode(&proc_self_comm_inode, 0x100b, S_IFREG | 0444,
			&proc_file_ops, (void *)(uintptr_t)PF_SELF_COMM);
	proc_init_inode(&proc_self_exe_inode, 0x100c, 0120000 | 0777,
			&proc_file_ops, (void *)(uintptr_t)PF_SELF_EXE);
	return vfs_mount_dir("proc", &proc_root_inode);
}
