/* SPDX-License-Identifier: GPL-2.0 */
#include <errno.h>
#include <ironos/native.h>
#include <ironos/start.h>
#include <sched.h>
#include <stdarg.h>
#include <stdint.h>
#include <string.h>
#include <sys/auxv.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <sys/time.h>
#include <unistd.h>

uid_t getuid(void)
{
	struct ironos_cred cred;

	if (ironos_getcred(&cred) < 0)
		return 0;
	return cred.uid;
}

uid_t geteuid(void)
{
	return getuid();
}

gid_t getgid(void)
{
	struct ironos_cred cred;

	if (ironos_getcred(&cred) < 0)
		return 0;
	return cred.gid;
}

gid_t getegid(void)
{
	return getgid();
}

ssize_t getrandom(void *buf, size_t buflen, unsigned int flags)
{
	long ret;

	if (!buf && buflen) {
		errno = EFAULT;
		return -1;
	}
	ret = ironos_getrandom(buf, buflen, flags);
	if (ret < 0) {
		errno = (int)(-ret);
		return -1;
	}
	return (ssize_t)ret;
}

long syscall(long number, ...)
{
	va_list ap;
	uintptr_t a0, a1, a2, a3, a4, a5;
	long ret;

	va_start(ap, number);
	a0 = va_arg(ap, uintptr_t);
	a1 = va_arg(ap, uintptr_t);
	a2 = va_arg(ap, uintptr_t);
	a3 = va_arg(ap, uintptr_t);
	a4 = va_arg(ap, uintptr_t);
	a5 = va_arg(ap, uintptr_t);
	va_end(ap);
	ret = ironos_syscall6(number, a0, a1, a2, a3, a4, a5);
	if (ret < 0 && ret >= -4095) {
		errno = (int)(-ret);
		return -1;
	}
	return ret;
}

static unsigned char aux_random[16];
static int aux_random_ready;

struct elf64_ehdr_aux {
	unsigned char ident[16];
	uint16_t type;
	uint16_t machine;
	uint32_t version;
	uint64_t entry;
	uint64_t phoff;
	uint64_t shoff;
	uint32_t flags;
	uint16_t ehsize;
	uint16_t phentsize;
	uint16_t phnum;
	uint16_t shentsize;
	uint16_t shnum;
	uint16_t shstrndx;
};

static int program_ehdr(struct elf64_ehdr_aux *out)
{
	uint64_t base = ironos_program_base;

	if (!base)
		return 0;
	memcpy(out, (const void *)(uintptr_t)base, sizeof(*out));
	return out->ident[0] == 0x7f && out->ident[1] == 'E' &&
	       out->ident[2] == 'L' && out->ident[3] == 'F';
}

int getentropy(void *buf, size_t len)
{
	ssize_t got;

	if (len > 256) {
		errno = EIO;
		return -1;
	}
	if (!len)
		return 0;
	got = getrandom(buf, len, 0);
	if (got != (ssize_t)len) {
		if (got >= 0)
			errno = EIO;
		return -1;
	}
	return 0;
}

unsigned long getauxval(unsigned long type)
{
	switch (type) {
	case AT_PAGESZ:
		return 4096;
	case AT_CLKTCK:
		return 100;
	case AT_UID:
	case AT_EUID:
		return getuid();
	case AT_GID:
	case AT_EGID:
		return getgid();
	case AT_SECURE:
		return 0;
	case AT_PLATFORM:
		return (unsigned long)(uintptr_t)"x86_64";
	case AT_HWCAP:
		/* FPU, TSC, CMOV, CLFLUSH, MMX, FXSR, SSE and SSE2. */
		return 0x0000000005806ba1UL;
	case AT_HWCAP2:
	case AT_BASE:
	case AT_FLAGS:
		return 0;
	case AT_EXECFN: {
		static char exec_path[1024];
		long n;

		if (exec_path[0])
			return (unsigned long)(uintptr_t)exec_path;
		n = ironos_readlink("/proc/self/exe", exec_path,
				    sizeof(exec_path) - 1);
		if (n <= 0)
			return 0;
		exec_path[n] = '\0';
		return (unsigned long)(uintptr_t)exec_path;
	}
	case AT_PHDR: {
		struct elf64_ehdr_aux eh;

		if (!program_ehdr(&eh) || !eh.phoff)
			return 0;
		return (unsigned long)(uintptr_t)(ironos_program_base + eh.phoff);
	}
	case AT_PHENT: {
		struct elf64_ehdr_aux eh;

		return program_ehdr(&eh) ? eh.phentsize : 0;
	}
	case AT_PHNUM: {
		struct elf64_ehdr_aux eh;

		return program_ehdr(&eh) ? eh.phnum : 0;
	}
	case AT_ENTRY: {
		struct elf64_ehdr_aux eh;

		if (!program_ehdr(&eh) || !eh.entry)
			return 0;
		return (unsigned long)(uintptr_t)(ironos_program_base + eh.entry);
	}
	case AT_RANDOM:
		if (!aux_random_ready) {
			(void)getrandom(aux_random, sizeof(aux_random), 0);
			aux_random_ready = 1;
		}
		return (unsigned long)(uintptr_t)aux_random;
	default:
		return 0;
	}
}

static char prctl_name[16] = "ironos";
static int prctl_dumpable = 1;
static int prctl_pdeathsig;

int prctl(int option, ...)
{
	va_list ap;
	uintptr_t a2 = 0;
	int ret = 0;

	va_start(ap, option);
	a2 = va_arg(ap, uintptr_t);
	va_end(ap);
	switch (option) {
	case PR_SET_NAME:
		if (!a2) {
			errno = EFAULT;
			return -1;
		}
		strncpy(prctl_name, (const char *)(uintptr_t)a2, sizeof(prctl_name) - 1);
		prctl_name[sizeof(prctl_name) - 1] = '\0';
		break;
	case PR_GET_NAME:
		if (!a2) {
			errno = EFAULT;
			return -1;
		}
		strncpy((char *)(uintptr_t)a2, prctl_name, sizeof(prctl_name));
		break;
	case PR_SET_DUMPABLE:
		prctl_dumpable = (int)a2;
		break;
	case PR_GET_DUMPABLE:
		ret = prctl_dumpable;
		break;
	case PR_SET_PDEATHSIG:
		prctl_pdeathsig = (int)a2;
		break;
	case PR_GET_PDEATHSIG:
		if (!a2) {
			errno = EFAULT;
			return -1;
		}
		*(int *)(uintptr_t)a2 = prctl_pdeathsig;
		break;
	case PR_GET_NO_NEW_PRIVS:
		ret = 0;
		break;
	case PR_GET_TIMERSLACK:
		ret = 50000;
		break;
	default:
		break;
	}
	return ret;
}

static struct rlimit rlimit_overrides[16];
static int rlimit_set[16];

static void default_rlimit(int resource, struct rlimit *out)
{
	out->rlim_cur = RLIM_INFINITY;
	out->rlim_max = RLIM_INFINITY;
	switch (resource) {
	case RLIMIT_NOFILE:
		out->rlim_cur = 64;
		out->rlim_max = 64;
		break;
	case RLIMIT_STACK:
		out->rlim_cur = 1024UL * 1024UL;
		out->rlim_max = 1024UL * 1024UL;
		break;
	case RLIMIT_CORE:
		out->rlim_cur = 0;
		out->rlim_max = 0;
		break;
	case RLIMIT_NPROC:
		out->rlim_cur = 128;
		out->rlim_max = 128;
		break;
	case RLIMIT_AS:
	case RLIMIT_DATA:
	case RLIMIT_RSS:
		out->rlim_cur = 256UL * 1024UL * 1024UL;
		out->rlim_max = 256UL * 1024UL * 1024UL;
		break;
	default:
		break;
	}
}

int getrlimit(int resource, struct rlimit *rlim)
{
	if (!rlim)
		return EFAULT;
	if (resource < 0 || resource >= 16)
		return EINVAL;
	if (rlimit_set[resource])
		*rlim = rlimit_overrides[resource];
	else
		default_rlimit(resource, rlim);
	return 0;
}

int setrlimit(int resource, const struct rlimit *rlim)
{
	if (!rlim)
		return EFAULT;
	if (resource < 0 || resource >= 16 || rlim->rlim_cur > rlim->rlim_max)
		return EINVAL;
	rlimit_overrides[resource] = *rlim;
	rlimit_set[resource] = 1;
	return 0;
}

int getrusage(int who, struct rusage *usage)
{
	(void)who;
	if (!usage)
		return EFAULT;
	memset(usage, 0, sizeof(*usage));
	return 0;
}

int sched_getaffinity(pid_t pid, size_t cpusetsize, cpu_set_t *mask)
{
	uint64_t kmask = 0;
	long ret;
	int cpu;

	if (!mask || !cpusetsize) {
		errno = EINVAL;
		return -1;
	}
	ret = ironos_get_affinity((unsigned int)pid, &kmask);
	if (ret < 0) {
		errno = (int)(-ret);
		return -1;
	}
	if (cpusetsize > sizeof(cpu_set_t))
		cpusetsize = sizeof(cpu_set_t);
	memset(mask, 0, cpusetsize);
	for (cpu = 0; cpu < 64 && cpu < (int)(cpusetsize * 8); cpu++)
		if (kmask & (1ULL << cpu))
			CPU_SET(cpu, mask);
	return 0;
}

int sched_setaffinity(pid_t pid, size_t cpusetsize, const cpu_set_t *mask)
{
	uint64_t kmask = 0;
	long ret;
	int cpu;

	if (!mask || !cpusetsize) {
		errno = EINVAL;
		return -1;
	}
	if (cpusetsize > sizeof(cpu_set_t))
		cpusetsize = sizeof(cpu_set_t);
	for (cpu = 0; cpu < 64 && cpu < (int)(cpusetsize * 8); cpu++)
		if (CPU_ISSET(cpu, mask))
			kmask |= 1ULL << cpu;
	ret = ironos_set_affinity((unsigned int)pid, kmask);
	if (ret < 0) {
		errno = (int)(-ret);
		return -1;
	}
	return 0;
}

int sched_getcpu(void)
{
	long cpu = ironos_getcpu();

	return cpu < 0 ? 0 : (int)cpu;
}

int sched_get_priority_max(int policy)
{
	(void)policy;
	return 0;
}

int sched_get_priority_min(int policy)
{
	(void)policy;
	return 0;
}

pid_t getpgid(pid_t pid)
{
	if (pid == 0)
		pid = getpid();
	if (pid < 0) {
		errno = ESRCH;
		return -1;
	}
	return pid;
}

pid_t getpgrp(void)
{
	return getpid();
}

int setpgid(pid_t pid, pid_t pgid)
{
	(void)pid;
	(void)pgid;
	return 0;
}

pid_t setsid(void)
{
	return getpid();
}

pid_t getsid(pid_t pid)
{
	return pid == 0 ? getpid() : pid;
}
