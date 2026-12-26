/* SPDX-License-Identifier: GPL-2.0 */
#include <ironos/start.h>
#include <ironos/native.h>
#include <ironos/signal.h>

#define PROBE_DIR "/iron/work/sysprobe"
#define PROBE_FILE PROBE_DIR "/data.txt"

static size_t text_len(const char *text)
{
	size_t length = 0;

	while (text[length])
		length++;
	return length;
}

void put_text(const char *text)
{
	(void)ironos_write(text, text_len(text));
}

void put_number(long value)
{
	char digits[24];
	int count = 0;
	unsigned long number;

	if (value < 0) {
		put_text("-");
		number = (unsigned long)(-value);
	} else {
		number = (unsigned long)value;
	}
	if (!number) {
		(void)ironos_write("0", 1);
		return;
	}
	while (number) {
		digits[count++] = (char)('0' + number % 10);
		number /= 10;
	}
	while (count--)
		(void)ironos_write(&digits[count], 1);
}

volatile int sig_seen;
volatile int sig_arg;

struct thread_shared {
	volatile int state;
	volatile unsigned long seen_tls;
};

struct thread_shared thread_test;

void thread_worker(void *arg)
{
	struct thread_shared *shared = arg;
	unsigned long tls = 0;

	__asm__ volatile("movq %%fs:0, %0" : "=r"(tls));
	shared->seen_tls = tls;
	__atomic_store_n(&shared->state, 1, __ATOMIC_RELEASE);
	(void)ironos_futex((void *)&shared->state,
			   IRONOS_FUTEX_WAKE | IRONOS_FUTEX_PRIVATE, 1, 0);
	ironos_exit();
}

volatile int group_tid_ok;

void group_thread(void *arg)
{
	const char *path = arg;
	long handle;

	if (ironos_gettid() != ironos_getpid())
		group_tid_ok = 1;
	ironos_sleep(150);
	handle = ironos_file_open(path, IRONOS_OPEN_WRITE |
				  IRONOS_OPEN_CREATE | IRONOS_OPEN_TRUNC);
	if (handle >= 0)
		ironos_file_close(handle);
	ironos_exit();
}

void on_sig(int sig)
{
	sig_arg = sig;
	sig_seen = 1;
}

char *alt_mem;
volatile int alt_seen;
volatile int alt_onstack;

void on_alt_sig(int sig, void *info, void *uc)
{
	char local;
	struct ironos_stack cur;

	(void)info;
	(void)uc;
	alt_seen = sig == 10 && &local >= alt_mem &&
		   &local < alt_mem + 16384;
	if (ironos_sigaltstack(0, &cur) == 0 &&
	    (cur.ss_flags & IRONOS_SS_ONSTACK))
		alt_onstack = 1;
}

void on_segv_quit(int sig)
{
	(void)sig;
	ironos_exit_code(0);
}

void segv_resume(void)
{
	ironos_exit_code(0);
}

void on_segv_info(int sig, void *vinfo, void *vuc)
{
	struct ironos_siginfo *info = vinfo;
	struct ironos_ucontext *uc = vuc;

	if (sig != 11 || info->si_signo != 11 ||
	    info->si_code != IRONOS_SEGV_MAPERR ||
	    info->fields.fault.si_addr !=
		(void *)(uintptr_t)0x8020000000ULL ||
	    !uc->uc_mcontext.gregs[IRONOS_REG_RIP])
		ironos_exit_code(7);
	uc->uc_mcontext.gregs[IRONOS_REG_RIP] =
		(uint64_t)(uintptr_t)segv_resume;
}

void touch_unmapped(void)
{
	volatile int *p = (volatile int *)(uintptr_t)0x8020000000ULL;

	*p = 1;
}

int texts_equal(const char *left, const char *right)
{
	while (*left && *left == *right) {
		left++;
		right++;
	}
	return *left == *right;
}

__attribute__((noreturn)) void fail(int step)
{
	put_text("sysprobe: FAIL step ");
	put_number(step);
	put_text("\n");
	ironos_exit();
}

#define REQUIRE(cond, step) do { if (!(cond)) fail(step); } while (0)
