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

static void put_text(const char *text)
{
	(void)ironos_write(text, text_len(text));
}

static void put_number(long value)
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

static volatile int sig_seen;
static volatile int sig_arg;

struct thread_shared {
	volatile int state;
	volatile unsigned long seen_tls;
};

static struct thread_shared thread_test;

static void thread_worker(void *arg)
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

static volatile int group_tid_ok;

static void group_thread(void *arg)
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

static void on_sig(int sig)
{
	sig_arg = sig;
	sig_seen = 1;
}

static char *alt_mem;
static volatile int alt_seen;
static volatile int alt_onstack;

static void on_alt_sig(int sig, void *info, void *uc)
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

static void on_segv_quit(int sig)
{
	(void)sig;
	ironos_exit_code(0);
}

static void segv_resume(void)
{
	ironos_exit_code(0);
}

static void on_segv_info(int sig, void *vinfo, void *vuc)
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

static void touch_unmapped(void)
{
	volatile int *p = (volatile int *)(uintptr_t)0x8020000000ULL;

	*p = 1;
}

static int texts_equal(const char *left, const char *right)
{
	while (*left && *left == *right) {
		left++;
		right++;
	}
	return *left == *right;
}

static __attribute__((noreturn)) void fail(int step)
{
	put_text("sysprobe: FAIL step ");
	put_number(step);
	put_text("\n");
	ironos_exit();
}

#define REQUIRE(cond, step) do { if (!(cond)) fail(step); } while (0)

__attribute__((noreturn)) void _start(struct ironos_start *start)
{
	struct ironos_stat info;
	char name[64];
	char buffer[8];
	const char *data = "abcdef";
	long handle;
	long result;
	int found;
	int step;

	if (start->argc > 1 && texts_equal(start->argv[1], "child")) {
		put_text("sysprobe: child ok pid=");
		put_number(ironos_getpid());
		put_text("\n");
		ironos_exit_code(7);
	}
	if (start->argc > 1 && texts_equal(start->argv[1], "sleeper")) {
		ironos_sleep(10000);
		ironos_exit_code(9);
	}
	if (start->argc > 1 && texts_equal(start->argv[1], "shmchild")) {
		long id = ironos_shm_open(0x51a7, 1);
		char *shared;

		if (id < 0)
			ironos_exit_code(1);
		shared = ironos_shm_map(id, IRONOS_PROT_READ |
					IRONOS_PROT_WRITE);
		if (!shared)
			ironos_exit_code(2);
		if (shared[0] != 'A')
			ironos_exit_code(3);
		shared[0] = 'Z';
		shared[4095] = 'Q';
		ironos_exit_code(0);
	}
	if (start->argc > 1 && texts_equal(start->argv[1], "futxchild")) {
		long id = ironos_shm_open(0x51a8, 1);
		unsigned int *shared;
		long res;

		if (id < 0)
			ironos_exit_code(1);
		shared = ironos_shm_map(id, IRONOS_PROT_READ |
					IRONOS_PROT_WRITE);
		if (!shared)
			ironos_exit_code(2);
		if (shared[0] != 1)
			ironos_exit_code(3);
		res = ironos_futex(shared, IRONOS_FUTEX_WAIT |
				   IRONOS_FUTEX_PRIVATE, 1, 2000);
		if (res == 0 && shared[0] == 2)
			ironos_exit_code(0);
		ironos_exit_code(4);
	}
	if (start->argc > 1 && texts_equal(start->argv[1], "group")) {
		void *stack = ironos_mmap(0, 65536, IRONOS_PROT_READ |
					  IRONOS_PROT_WRITE,
					  IRONOS_MAP_ANONYMOUS |
					  IRONOS_MAP_PRIVATE);
		void *top;
		int i;

		if (!stack)
			ironos_exit_code(1);
		group_tid_ok = 0;
		top = (void *)((((uintptr_t)stack + 65536) & ~15UL) - 8);
		if (ironos_thread_create(group_thread, top,
					 (void *)(PROBE_DIR "/group-marker"),
					 0) <= 0)
			ironos_exit_code(2);
		for (i = 0; i < 50 && !group_tid_ok; i++)
			ironos_sleep(1);
		if (!group_tid_ok)
			ironos_exit_group(6);
		ironos_exit_group(5);
	}
	if (start->argc > 1 && texts_equal(start->argv[1], "segvinfo")) {
		if (ironos_sigaction_info(11, on_segv_info,
					  ironos_sigreturn_restorer) != 0)
			ironos_exit_code(4);
		touch_unmapped();
		ironos_exit_code(9);
	}
	if (start->argc > 1 && texts_equal(start->argv[1], "segv")) {
		if (ironos_sigaction(11, on_segv_quit,
				     ironos_sigreturn_restorer) != 0)
			ironos_exit_code(4);
		touch_unmapped();
		ironos_exit_code(9);
	}
	if (start->argc > 1 && texts_equal(start->argv[1], "segvbare")) {
		touch_unmapped();
		ironos_exit_code(8);
	}
	if (start->argc > 1 && texts_equal(start->argv[1], "protread")) {
		volatile char *page = ironos_mmap(0, 4096,
						  IRONOS_PROT_READ |
						  IRONOS_PROT_WRITE,
						  IRONOS_MAP_ANONYMOUS |
						  IRONOS_MAP_PRIVATE);

		if (!page)
			ironos_exit_code(1);
		page[0] = 'x';
		if (ironos_mprotect((void *)page, 4096, IRONOS_PROT_READ) != 0)
			ironos_exit_code(2);
		page[0] = 'y';
		ironos_exit_code(3);
	}
	if (start->argc > 1 && texts_equal(start->argv[1], "protnone")) {
		volatile char *page = ironos_mmap(0, 4096,
						  IRONOS_PROT_READ |
						  IRONOS_PROT_WRITE,
						  IRONOS_MAP_ANONYMOUS |
						  IRONOS_MAP_PRIVATE);

		if (!page)
			ironos_exit_code(1);
		page[0] = 'z';
		if (ironos_mprotect((void *)page, 4096, 0) != 0)
			ironos_exit_code(2);
		if (page[0] == 'z')
			ironos_exit_code(3);
		ironos_exit_code(4);
	}
	if (start->argc > 1 && texts_equal(start->argv[1], "netserver2")) {
		char req[8];
		long lfd, afd, n;

		lfd = ironos_net_listen(18082);
		if (lfd < 0)
			ironos_exit_code(4);
		put_text("sysprobe: netserver2 listening\n");
		afd = ironos_net_accept(lfd, 10000);
		if (afd < 0)
			ironos_exit_code(5);
		n = ironos_net_recv(afd, req, 5, 5000);
		if (n != 5 || req[0] != 'h' || req[4] != 'o')
			ironos_exit_code(6);
		n = ironos_net_send(afd, "world", 5);
		if (n != 5)
			ironos_exit_code(7);
		ironos_net_close(afd);
		ironos_net_close(lfd);
		put_text("sysprobe: netserver2 ok\n");
		ironos_exit_code(0);
	}
	if (start->argc > 1 && texts_equal(start->argv[1], "netserver")) {
		long lfd = ironos_net_listen(18081);
		long afd;

		if (lfd < 0)
			ironos_exit_code(4);
		afd = ironos_net_accept(lfd, 50);
		if (afd >= 0)
			ironos_exit_code(5);
		if (ironos_net_close(lfd) != 0)
			ironos_exit_code(6);
		ironos_exit_code(0);
	}
	if (start->argc > 1 && texts_equal(start->argv[1], "sigalt")) {
		struct ironos_stack ss;
		struct ironos_stack old;

		alt_mem = ironos_mmap(0, 16384, IRONOS_PROT_READ |
				      IRONOS_PROT_WRITE,
				      IRONOS_MAP_ANONYMOUS |
				      IRONOS_MAP_PRIVATE);
		if (!alt_mem)
			ironos_exit_code(4);
		ss.ss_sp = alt_mem;
		ss.ss_flags = 0;
		ss.ss_size = 16384;
		if (ironos_sigaltstack(&ss, &old) != 0 ||
		    old.ss_flags != IRONOS_SS_DISABLE)
			ironos_exit_code(5);
		if (ironos_rt_sigaction(10, on_alt_sig,
					ironos_sigreturn_restorer,
					IRONOS_SA_SIGINFO |
					IRONOS_SA_ONSTACK) != 0)
			ironos_exit_code(6);
		if (ironos_kill(ironos_getpid(), 10) != 0)
			ironos_exit_code(7);
		if (!alt_seen || !alt_onstack)
			ironos_exit_code(8);
		if (ironos_sigaltstack(0, &old) != 0 ||
		    old.ss_sp != alt_mem || old.ss_size != 16384 ||
		    (old.ss_flags & IRONOS_SS_ONSTACK))
			ironos_exit_code(9);
		ss.ss_flags = IRONOS_SS_DISABLE;
		if (ironos_sigaltstack(&ss, &old) != 0)
			ironos_exit_code(10);
		if (ironos_sigaltstack(0, &old) != 0 ||
		    !(old.ss_flags & IRONOS_SS_DISABLE))
			ironos_exit_code(11);
		ironos_exit_code(0);
	}
	if (start->argc > 1 && texts_equal(start->argv[1], "sigblock")) {
		uint32_t block = 1u << 10;
		uint32_t clear = 0;
		uint32_t old = 0;
		uint32_t now = 0;

		if (ironos_sigaction(10, on_sig,
				     ironos_sigreturn_restorer) != 0)
			ironos_exit_code(4);
		if (ironos_sigprocmask(IRONOS_SIG_BLOCK, &block, &old) != 0 ||
		    old != 0)
			ironos_exit_code(5);
		if (ironos_kill(ironos_getpid(), 10) != 0)
			ironos_exit_code(6);
		ironos_sleep(20);
		if (sig_seen)
			ironos_exit_code(7);
		if (ironos_sigprocmask(IRONOS_SIG_SETMASK, &clear, &now) != 0 ||
		    now != block)
			ironos_exit_code(8);
		if (!sig_seen || sig_arg != 10)
			ironos_exit_code(9);
		if (ironos_sigprocmask(IRONOS_SIG_SETMASK, 0, &now) != 0 ||
		    now != 0)
			ironos_exit_code(10);
		ironos_exit_code(0);
	}
	if (start->argc > 1 && texts_equal(start->argv[1], "sigsleep")) {
		int i;

		if (ironos_sigaction(10, on_sig, ironos_sigreturn_restorer) != 0)
			ironos_exit_code(4);
		for (i = 0; i < 200 && !sig_seen; i++)
			ironos_sleep(10);
		if (sig_seen && sig_arg == 10)
			ironos_exit_code(0);
		ironos_exit_code(5);
	}
	put_text("sysprobe: begin\n");

	(void)ironos_unlink(PROBE_FILE);
	(void)ironos_rmdir(PROBE_DIR);
	REQUIRE(ironos_mkdir(PROBE_DIR) == 0, 1);
	REQUIRE(ironos_mkdir(PROBE_DIR) < 0, 2);

	REQUIRE(ironos_stat(PROBE_DIR, &info) == 0, 3);
	REQUIRE((info.mode & 0170000) == 0040000, 4);
	REQUIRE(info.ino != 0, 5);

	handle = ironos_file_open(PROBE_FILE,
				  IRONOS_OPEN_READ | IRONOS_OPEN_WRITE |
				  IRONOS_OPEN_CREATE | IRONOS_OPEN_TRUNC);
	REQUIRE(handle >= 0, 6);
	REQUIRE(ironos_file_write(handle, data, 6) == 6, 7);
	REQUIRE(ironos_file_close(handle) == 0, 8);

	REQUIRE(ironos_stat(PROBE_FILE, &info) == 0, 9);
	REQUIRE((info.mode & 0170000) == 0100000, 10);
	REQUIRE(info.size == 6, 11);

	handle = ironos_file_open(PROBE_FILE, IRONOS_OPEN_READ);
	REQUIRE(handle >= 0, 12);
	buffer[0] = 0;
	REQUIRE(ironos_file_read(handle, buffer, 2) == 2, 13);
	REQUIRE(buffer[0] == 'a' && buffer[1] == 'b', 14);
	REQUIRE(ironos_file_seek(handle, -1, IRONOS_SEEK_CUR) == 1, 15);
	REQUIRE(ironos_file_read(handle, buffer, 1) == 1, 16);
	REQUIRE(buffer[0] == 'b', 17);
	REQUIRE(ironos_file_seek(handle, 4, IRONOS_SEEK_SET) == 4, 18);
	REQUIRE(ironos_file_read(handle, buffer, 1) == 1, 19);
	REQUIRE(buffer[0] == 'e', 20);
	REQUIRE(ironos_file_seek(handle, -1, IRONOS_SEEK_END) == 5, 21);
	REQUIRE(ironos_file_read(handle, buffer, 1) == 1, 22);
	REQUIRE(buffer[0] == 'f', 23);
	REQUIRE(ironos_file_seek(handle, 99, IRONOS_SEEK_SET) < 0, 24);
	REQUIRE(ironos_file_seek(handle, 0, 99) < 0, 25);
	REQUIRE(ironos_file_close(handle) == 0, 26);

	found = 0;
	REQUIRE(ironos_readdir(PROBE_DIR, 0, name, 0) < 0, 27);
	for (step = 0; step < 32; step++) {
		result = ironos_readdir(PROBE_DIR, (unsigned long)step, name,
					sizeof(name));
		REQUIRE(result >= 0, 28);
		if (result == 0)
			break;
		if (texts_equal(name, "data.txt"))
			found = 1;
	}
	REQUIRE(found, 29);

	REQUIRE(ironos_chdir("/iron/work") == 0, 30);
	buffer[0] = 0;
	result = ironos_getcwd(name, sizeof(name));
	REQUIRE(result == 11, 31);
	REQUIRE(texts_equal(name, "/iron/work"), 32);
	REQUIRE(ironos_chdir("sysprobe") == 0, 33);
	result = ironos_getcwd(name, sizeof(name));
	REQUIRE(result == 20, 34);
	REQUIRE(texts_equal(name, "/iron/work/sysprobe"), 35);
	REQUIRE(ironos_mkdir("sub") == 0, 36);
	handle = ironos_file_open("sub/rel.txt",
				  IRONOS_OPEN_READ | IRONOS_OPEN_WRITE |
				  IRONOS_OPEN_CREATE | IRONOS_OPEN_TRUNC);
	REQUIRE(handle >= 0, 37);
	REQUIRE(ironos_file_write(handle, "rel", 3) == 3, 38);
	REQUIRE(ironos_file_close(handle) == 0, 39);
	REQUIRE(ironos_stat("sub/rel.txt", &info) == 0, 40);
	REQUIRE(info.size == 3, 41);
	REQUIRE(ironos_chdir("sub") == 0, 42);
	REQUIRE(ironos_stat("rel.txt", &info) == 0, 43);
	REQUIRE(ironos_chdir("..") == 0, 44);
	REQUIRE(ironos_rmdir("sub") < 0, 77);
	REQUIRE(ironos_unlink("sub/rel.txt") == 0, 45);
	REQUIRE(ironos_unlink("sub") < 0, 78);
	REQUIRE(ironos_rmdir("sub") == 0, 79);
	REQUIRE(ironos_chdir("..") == 0, 47);
	REQUIRE(ironos_getcwd(name, sizeof(name)) == 11, 48);
	REQUIRE(texts_equal(name, "/iron/work"), 49);
	REQUIRE(ironos_chdir("/") == 0, 50);
	REQUIRE(ironos_getcwd(name, sizeof(name)) == 2, 51);
	REQUIRE(texts_equal(name, "/"), 52);

	(void)ironos_unlink("/sp-old");
	(void)ironos_unlink("/sp-new");
	handle = ironos_file_open("/sp-old",
				  IRONOS_OPEN_READ | IRONOS_OPEN_WRITE |
				  IRONOS_OPEN_CREATE | IRONOS_OPEN_TRUNC);
	REQUIRE(handle >= 0, 53);
	REQUIRE(ironos_file_write(handle, "x", 1) == 1, 54);
	REQUIRE(ironos_file_close(handle) == 0, 55);
	REQUIRE(ironos_rename("/sp-old", "/sp-new") == 0, 56);
	REQUIRE(ironos_stat("/sp-old", &info) < 0, 57);
	REQUIRE(ironos_stat("/sp-new", &info) == 0, 58);
	REQUIRE(info.size == 1, 59);
	REQUIRE(ironos_unlink("/sp-new") == 0, 60);

	(void)ironos_unlink("/sp-redir.txt");
	REQUIRE(ironos_redirect("/sp-redir.txt",
				IRONOS_OPEN_WRITE | IRONOS_OPEN_CREATE |
				IRONOS_OPEN_TRUNC) == 0, 61);
	put_text("hello-redir");
	REQUIRE(ironos_redirect(0, 0) == 0, 62);
	REQUIRE(ironos_stat("/sp-redir.txt", &info) == 0, 63);
	REQUIRE(info.size == 11, 64);
	handle = ironos_file_open("/sp-redir.txt", IRONOS_OPEN_READ);
	REQUIRE(handle >= 0, 65);
	buffer[0] = 0;
	REQUIRE(ironos_file_read(handle, buffer, 5) == 5, 66);
	REQUIRE(buffer[0] == 'h' && buffer[4] == 'o', 67);
	REQUIRE(ironos_file_close(handle) == 0, 68);
	REQUIRE(ironos_unlink("/sp-redir.txt") == 0, 69);

	{
		char *mapped;
		char check[8];
		long map_handle;

		map_handle = ironos_file_open(PROBE_FILE,
					      IRONOS_OPEN_READ |
					      IRONOS_OPEN_WRITE);
		REQUIRE(map_handle >= 0, 111);
		mapped = ironos_mmap_file(map_handle, 6,
					  IRONOS_PROT_READ |
					  IRONOS_PROT_WRITE);
		REQUIRE(mapped != 0, 112);
		REQUIRE(mapped[0] == 'a' && mapped[5] == 'f', 113);
		mapped[1] = 'B';
		mapped[5] = 'F';
		REQUIRE(ironos_msync_file(map_handle, mapped, 6, 0) == 6,
			114);
		REQUIRE(ironos_file_close(map_handle) == 0, 115);
		map_handle = ironos_file_open(PROBE_FILE, IRONOS_OPEN_READ);
		REQUIRE(map_handle >= 0, 116);
		REQUIRE(ironos_file_read(map_handle, check, 6) == 6, 117);
		REQUIRE(check[0] == 'a' && check[1] == 'B' &&
			check[5] == 'F', 118);
		REQUIRE(ironos_file_close(map_handle) == 0, 119);
	}

	{
		long id = ironos_shm_open(0x51a7, 1);
		char *shared;
		char *shm_argv[3];
		unsigned int code = 0;
		long child;

		REQUIRE(id >= 0, 120);
		shared = ironos_shm_map(id, IRONOS_PROT_READ |
					IRONOS_PROT_WRITE);
		REQUIRE(shared != 0, 121);
		shared[0] = 'A';
		shared[4095] = '0';
		shm_argv[0] = start->execfn;
		shm_argv[1] = "shmchild";
		shm_argv[2] = 0;
		child = ironos_spawn(start->execfn, shm_argv);
		REQUIRE(child > 0, 122);
		REQUIRE(ironos_wait(child, &code) == child, 123);
		REQUIRE(code == 0, 124);
		REQUIRE(shared[0] == 'Z' && shared[4095] == 'Q', 125);
		put_text("sysprobe: shared memory ok\n");
	}

	REQUIRE(ironos_unlink(PROBE_FILE) == 0, 70);
	REQUIRE(ironos_stat(PROBE_FILE, &info) < 0, 71);
	REQUIRE(ironos_unlink(PROBE_DIR) < 0, 72);
	REQUIRE(ironos_rename(PROBE_DIR, PROBE_DIR "-moved") == 0, 80);
	REQUIRE(ironos_stat(PROBE_DIR, &info) < 0, 81);
	REQUIRE(ironos_stat(PROBE_DIR "-moved", &info) == 0, 82);
	REQUIRE(ironos_rmdir(PROBE_DIR "-moved") == 0, 83);
	REQUIRE(ironos_stat(PROBE_DIR "-moved", &info) < 0, 84);

	{
		char *argv[3];
		unsigned int code = 0;
		long child;

		argv[0] = start->execfn;
		argv[1] = "child";
		argv[2] = 0;
		result = ironos_spawn(start->execfn, argv);
		REQUIRE(result > 0, 74);
		put_text("sysprobe: spawned pid ");
		put_number(result);
		put_text("\n");
		child = ironos_wait(result, &code);
		REQUIRE(child == result, 75);
		REQUIRE(code == 7, 76);
		put_text("sysprobe: wait code ");
		put_number((long)code);
		put_text("\n");
	}

	{
		unsigned int code = 0;
		long child;
		char *kill_argv[3];

		kill_argv[0] = start->execfn;
		kill_argv[1] = "sleeper";
		kill_argv[2] = 0;
		child = ironos_spawn(start->execfn, kill_argv);
		REQUIRE(child > 0, 85);
		REQUIRE(ironos_kill(child, 0) == 0, 86);
		REQUIRE(ironos_kill(child, 2) == 0, 87);
		REQUIRE(ironos_wait(child, &code) == child, 88);
		REQUIRE(code == 130, 89);
		put_text("sysprobe: killed code ");
		put_number((long)code);
		put_text("\n");
	}

	{
		int fds[2];
		char pbuf[8];
		long dup;

		REQUIRE(ironos_pipe(fds) == 0, 90);
		REQUIRE(fds[0] >= 0 && fds[1] >= 0 && fds[0] != fds[1], 91);
		REQUIRE(ironos_file_write(fds[1], "pipe", 4) == 4, 92);
		REQUIRE(ironos_file_read(fds[0], pbuf, 4) == 4, 93);
		REQUIRE(pbuf[0] == 'p' && pbuf[3] == 'e', 94);
		REQUIRE(ironos_file_seek(fds[0], 0, IRONOS_SEEK_SET) < 0, 95);
		dup = ironos_dup2(fds[0], 12);
		REQUIRE(dup == 12, 96);
		REQUIRE(ironos_file_close(fds[0]) == 0, 97);
		REQUIRE(ironos_file_write(fds[1], "dup", 3) == 3, 98);
		REQUIRE(ironos_file_read(12, pbuf, 3) == 3, 99);
		REQUIRE(pbuf[0] == 'd' && pbuf[2] == 'p', 100);
		REQUIRE(ironos_file_close(fds[1]) == 0, 101);
		REQUIRE(ironos_file_read(12, pbuf, 4) == 0, 102);
		REQUIRE(ironos_file_close(12) == 0, 103);
	}

	{
		char *mem;

		mem = ironos_mmap(0, 8192, IRONOS_PROT_READ | IRONOS_PROT_WRITE,
				  IRONOS_MAP_ANONYMOUS | IRONOS_MAP_PRIVATE);
		REQUIRE(mem != 0, 104);
		mem[0] = 'x';
		mem[8191] = 'y';
		REQUIRE(mem[0] == 'x' && mem[8191] == 'y', 105);
		REQUIRE(ironos_mmap((void *)0x1000, 4096,
				    IRONOS_PROT_READ | IRONOS_PROT_WRITE,
				    IRONOS_MAP_ANONYMOUS |
				    IRONOS_MAP_PRIVATE) == 0, 106);
		REQUIRE(ironos_mmap(0, 0, IRONOS_PROT_READ,
				    IRONOS_MAP_ANONYMOUS) == 0, 107);
	}

	{
		struct ironos_proc_info list[16];
		long count = ironos_procs(list, 16);
		long self = ironos_getpid();
		int found = 0;
		int j;

		REQUIRE(count > 0, 108);
		for (j = 0; j < count; j++) {
			if ((long)list[j].pid == self) {
				found = 1;
				REQUIRE((list[j].flags & 1) != 0, 109);
			}
		}
		REQUIRE(found, 110);
	}

	{
		char *mem;
		char *again;
		long id;
		unsigned int *shared;
		char *fut_argv[3];
		unsigned int code = 0;
		long child;
		long woken;

		mem = ironos_mmap(0, 8192, IRONOS_PROT_READ |
				  IRONOS_PROT_WRITE,
				  IRONOS_MAP_ANONYMOUS | IRONOS_MAP_PRIVATE);
		REQUIRE(mem != 0, 132);
		mem[0] = 'x';
		REQUIRE(ironos_mprotect(mem, 8192, IRONOS_PROT_READ) == 0, 133);
		REQUIRE(ironos_mprotect(mem, 8192, IRONOS_PROT_READ |
					IRONOS_PROT_WRITE) == 0, 134);
		REQUIRE(mem[0] == 'x', 135);
		REQUIRE(ironos_mprotect(mem + 1, 4096, IRONOS_PROT_READ) < 0,
			136);
		REQUIRE(ironos_munmap(mem, 8192) == 0, 137);
		again = ironos_mmap(mem, 4096, IRONOS_PROT_READ |
				    IRONOS_PROT_WRITE,
				    IRONOS_MAP_ANONYMOUS | IRONOS_MAP_PRIVATE |
				    IRONOS_MAP_FIXED);
		REQUIRE(again == mem, 138);
		REQUIRE(again[0] == 0, 139);
		REQUIRE(ironos_munmap(again, 4096) == 0, 140);

		{
			unsigned int *word = ironos_mmap(0, 4096,
					IRONOS_PROT_READ | IRONOS_PROT_WRITE,
					IRONOS_MAP_ANONYMOUS |
					IRONOS_MAP_PRIVATE);

			REQUIRE(word != 0, 141);
			*word = 5;
			REQUIRE(ironos_futex(word, IRONOS_FUTEX_WAIT, 9, 0) < 0,
				142);
			REQUIRE(ironos_futex(word, IRONOS_FUTEX_WAIT, 5, 10) < 0,
				143);
			REQUIRE(ironos_futex(word, IRONOS_FUTEX_WAKE, 1, 0) == 0,
				144);
			REQUIRE(ironos_munmap(word, 4096) == 0, 145);
		}

		id = ironos_shm_open(0x51a8, 1);
		REQUIRE(id >= 0, 146);
		shared = ironos_shm_map(id, IRONOS_PROT_READ |
					IRONOS_PROT_WRITE);
		REQUIRE(shared != 0, 147);
		shared[0] = 1;
		fut_argv[0] = start->execfn;
		fut_argv[1] = "futxchild";
		fut_argv[2] = 0;
		child = ironos_spawn(start->execfn, fut_argv);
		REQUIRE(child > 0, 148);
		ironos_sleep(50);
		shared[0] = 2;
		woken = ironos_futex(shared, IRONOS_FUTEX_WAKE |
				     IRONOS_FUTEX_PRIVATE, 1, 0);
		REQUIRE(woken >= 1, 149);
		REQUIRE(ironos_wait(child, &code) == child, 150);
		REQUIRE(code == 0, 151);
		put_text("sysprobe: mmap/mprotect/futex ok\n");
	}

	{
		char *sig_argv[3];
		unsigned int code = 0;
		long child;

		REQUIRE(ironos_sigaction(0, on_sig, ironos_sigreturn_restorer) < 0,
			126);
		REQUIRE(ironos_sigaction(10, 0, 0) == 0, 127);
		sig_argv[0] = start->execfn;
		sig_argv[1] = "sigsleep";
		sig_argv[2] = 0;
		child = ironos_spawn(start->execfn, sig_argv);
		REQUIRE(child > 0, 128);
		ironos_sleep(30);
		REQUIRE(ironos_kill(child, 10) == 0, 129);
		REQUIRE(ironos_wait(child, &code) == child, 130);
		REQUIRE(code == 0, 131);
		put_text("sysprobe: signal handler ok\n");
	}

	{
		unsigned long tls[4];
		unsigned long got = 0;

		tls[0] = 0x1234abcdUL;
		tls[1] = 0x5678UL;
		REQUIRE(ironos_set_fs_base(tls) == 0, 152);
		__asm__ volatile("movq %%fs:0, %0" : "=r"(got));
		REQUIRE(got == tls[0], 153);
		REQUIRE(ironos_get_fs_base() == tls, 154);
		REQUIRE(ironos_set_fs_base((void *)0x1000) < 0, 155);
		REQUIRE(ironos_set_fs_base(0) == 0, 156);
		REQUIRE(ironos_get_fs_base() == 0, 157);
		put_text("sysprobe: tls fs base ok\n");
	}

	{
		long pids[12];
		char *task_argv[3];
		unsigned int code = 0;
		int i;
		int ok = 1;

		task_argv[0] = start->execfn;
		task_argv[1] = "sleeper";
		task_argv[2] = 0;
		for (i = 0; i < 12; i++) {
			pids[i] = ironos_spawn(start->execfn, task_argv);
			if (pids[i] <= 0) {
				ok = 0;
				break;
			}
		}
		REQUIRE(ok, 158);
		for (i = 0; i < 12; i++)
			REQUIRE(ironos_kill(pids[i], 2) == 0, 159);
		for (i = 0; i < 12; i++)
			REQUIRE(ironos_wait(pids[i], &code) == pids[i], 160);
		put_text("sysprobe: 12 concurrent tasks ok\n");
	}

	{
		unsigned long tls[2];
		void *stack;
		void *stack_top;
		long tid;

		stack = ironos_mmap(0, 65536, 3, IRONOS_MAP_ANONYMOUS |
				    IRONOS_MAP_PRIVATE);
		REQUIRE(stack != 0, 161);
		stack_top = (void *)(((uintptr_t)stack + 65536) & ~15UL);
		stack_top = (void *)((uintptr_t)stack_top - 8);
		tls[0] = 0x51a7c0deUL;
		thread_test.state = 0;
		thread_test.seen_tls = 0;
		tid = ironos_thread_create(thread_worker, stack_top,
					   &thread_test, tls);
		REQUIRE(tid > 0, 162);
		while (__atomic_load_n(&thread_test.state,
				       __ATOMIC_ACQUIRE) == 0) {
			long r = ironos_futex((void *)&thread_test.state,
					      IRONOS_FUTEX_WAIT |
					      IRONOS_FUTEX_PRIVATE, 0, 2000);
			if (r == -110)
				break;
		}
		REQUIRE(thread_test.state == 1, 163);
		REQUIRE(thread_test.seen_tls == tls[0], 164);
		REQUIRE(ironos_get_fs_base() == 0, 165);
		REQUIRE(ironos_thread_create(thread_worker,
					     (void *)0x1000, 0, 0) < 0, 166);
		ironos_sleep(50);
		REQUIRE(ironos_munmap(stack, 65536) == 0, 167);
		put_text("sysprobe: thread shared address space ok\n");
	}

	{
		size_t big_len = 128UL * 1024 * 1024;
		char *big;

		big = ironos_mmap(0, big_len, IRONOS_PROT_READ |
				  IRONOS_PROT_WRITE,
				  IRONOS_MAP_ANONYMOUS | IRONOS_MAP_PRIVATE);
		REQUIRE(big != 0, 168);
		REQUIRE(big[0] == 0, 169);
		big[big_len - 1] = 'z';
		REQUIRE(big[big_len - 1] == 'z', 170);
		REQUIRE(ironos_munmap(big, big_len) == 0, 171);
		put_text("sysprobe: lazy 128MB mmap ok\n");
	}

	{
		char *group_argv[3];
		unsigned int gcode = 0;
		struct ironos_stat st;
		long gp;

		group_argv[0] = start->execfn;
		group_argv[1] = "group";
		group_argv[2] = 0;
		(void)ironos_unlink(PROBE_DIR "/group-marker");
		gp = ironos_spawn(start->execfn, group_argv);
		REQUIRE(gp > 0, 172);
		REQUIRE(ironos_wait(gp, &gcode) == gp, 173);
		REQUIRE(gcode == 5, 174);
		ironos_sleep(300);
		REQUIRE(ironos_stat(PROBE_DIR "/group-marker", &st) < 0, 175);
		put_text("sysprobe: exit_group ok\n");
	}

	{
		char *segv_argv[3];
		unsigned int scode = 0;
		long sp;

		segv_argv[0] = start->execfn;
		segv_argv[1] = "segv";
		segv_argv[2] = 0;
		sp = ironos_spawn(start->execfn, segv_argv);
		REQUIRE(sp > 0, 176);
		REQUIRE(ironos_wait(sp, &scode) == sp, 177);
		REQUIRE(scode == 0, 178);
		segv_argv[1] = "segvbare";
		sp = ironos_spawn(start->execfn, segv_argv);
		REQUIRE(sp > 0, 179);
		REQUIRE(ironos_wait(sp, &scode) == sp, 180);
		REQUIRE(scode == 139, 181);
		put_text("sysprobe: fault signal dispatch ok\n");
	}

	{
		volatile char *page;
		char *prot_argv[3];
		unsigned int pcode = 0;
		long pp;

		page = ironos_mmap(0, 4096, IRONOS_PROT_READ |
				   IRONOS_PROT_WRITE,
				   IRONOS_MAP_ANONYMOUS | IRONOS_MAP_PRIVATE);
		REQUIRE(page != 0, 182);
		page[0] = 'Q';
		REQUIRE(ironos_mprotect((void *)page, 4096, 0) == 0, 183);
		REQUIRE(ironos_mprotect((void *)page, 4096, IRONOS_PROT_READ |
					IRONOS_PROT_WRITE) == 0, 184);
		REQUIRE(page[0] == 'Q', 185);
		REQUIRE(ironos_munmap((void *)page, 4096) == 0, 186);
		prot_argv[0] = start->execfn;
		prot_argv[1] = "protread";
		prot_argv[2] = 0;
		pp = ironos_spawn(start->execfn, prot_argv);
		REQUIRE(pp > 0, 187);
		REQUIRE(ironos_wait(pp, &pcode) == pp, 188);
		REQUIRE(pcode == 139, 189);
		prot_argv[1] = "protnone";
		pp = ironos_spawn(start->execfn, prot_argv);
		REQUIRE(pp > 0, 190);
		REQUIRE(ironos_wait(pp, &pcode) == pp, 191);
		REQUIRE(pcode == 139, 192);
		put_text("sysprobe: mprotect none/ro protection ok\n");
	}

	{
		char *info_argv[3];
		unsigned int icode = 0;
		long ip;

		info_argv[0] = start->execfn;
		info_argv[1] = "segvinfo";
		info_argv[2] = 0;
		ip = ironos_spawn(start->execfn, info_argv);
		REQUIRE(ip > 0, 193);
		REQUIRE(ironos_wait(ip, &icode) == ip, 194);
		REQUIRE(icode == 0, 195);
		put_text("sysprobe: SIGSEGV siginfo/ucontext sigreturn ok\n");
	}

	{
		char dbuf[8];
		struct ironos_stat st;
		long dfd, ddup;

		(void)ironos_unlink("/sp-dupstat.txt");
		dfd = ironos_file_open("/sp-dupstat.txt",
				       IRONOS_OPEN_READ | IRONOS_OPEN_WRITE |
				       IRONOS_OPEN_CREATE | IRONOS_OPEN_TRUNC);
		REQUIRE(dfd >= 0, 196);
		REQUIRE(ironos_file_write(dfd, "dupstat", 7) == 7, 197);
		ddup = ironos_dup(dfd);
		REQUIRE(ddup >= 0 && ddup != dfd, 198);
		REQUIRE(ironos_fstat(ddup, &st) == 0, 199);
		REQUIRE(st.size == 7 && (st.mode & 0170000) == 0100000, 200);
		REQUIRE(ironos_file_seek(ddup, 0, IRONOS_SEEK_SET) == 0, 201);
		REQUIRE(ironos_file_read(dfd, dbuf, 7) == 7, 202);
		REQUIRE(dbuf[0] == 'd' && dbuf[6] == 't', 203);
		REQUIRE(ironos_dup(1000) < 0, 204);
		REQUIRE(ironos_fstat(1000, &st) < 0, 205);
		REQUIRE(ironos_file_close(dfd) == 0, 206);
		REQUIRE(ironos_file_read(ddup, dbuf, 1) == 0, 207);
		REQUIRE(ironos_file_close(ddup) == 0, 208);
		REQUIRE(ironos_unlink("/sp-dupstat.txt") == 0, 209);
		put_text("sysprobe: dup/fstat ok\n");
	}

	{
		char *mask_argv[3];
		unsigned int mcode = 0;
		long mp;

		mask_argv[0] = start->execfn;
		mask_argv[1] = "sigblock";
		mask_argv[2] = 0;
		mp = ironos_spawn(start->execfn, mask_argv);
		REQUIRE(mp > 0, 210);
		REQUIRE(ironos_wait(mp, &mcode) == mp, 211);
		REQUIRE(mcode == 0, 212);
		put_text("sysprobe: sigprocmask defer/unblock ok\n");
	}

	{
		struct ironos_timespec a, b, real;

		REQUIRE(ironos_clock_gettime(IRONOS_CLOCK_MONOTONIC, &a) == 0,
			216);
		ironos_sleep(30);
		REQUIRE(ironos_clock_gettime(IRONOS_CLOCK_MONOTONIC, &b) == 0,
			217);
		REQUIRE((b.tv_sec > a.tv_sec) ||
			(b.tv_sec == a.tv_sec && b.tv_nsec > a.tv_nsec), 218);
		REQUIRE(ironos_clock_gettime(IRONOS_CLOCK_REALTIME, &real) == 0,
			219);
		REQUIRE(real.tv_sec > 1700000000LL && real.tv_nsec >= 0 &&
			real.tv_nsec < 1000000000LL, 220);
		REQUIRE(ironos_clock_gettime(7, &real) < 0, 221);
		put_text("sysprobe: clock_gettime ok\n");
	}

	{
		unsigned char r1[32], r2[32];
		size_t i;
		int diff = 0;

		for (i = 0; i < sizeof(r1); i++) {
			r1[i] = 0;
			r2[i] = 0;
		}
		REQUIRE(ironos_getrandom(r1, sizeof(r1), 0) ==
			(long)sizeof(r1), 222);
		REQUIRE(ironos_getrandom(r2, sizeof(r2), 0) ==
			(long)sizeof(r2), 223);
		for (i = 0; i < sizeof(r1); i++) {
			if (r1[i])
				diff = 1;
			if (r1[i] != r2[i])
				diff |= 2;
		}
		REQUIRE(diff == 3, 224);
		REQUIRE(ironos_getrandom(r1, sizeof(r1), 1) < 0, 225);
		put_text("sysprobe: getrandom ok\n");
	}

	{
		long lfd;
		char *probe_argv[3];

		lfd = ironos_net_listen(18080);
		REQUIRE(lfd >= 0, 226);
		REQUIRE(ironos_net_listen(18080) < 0, 227);
		REQUIRE(ironos_net_poll(lfd) == 0, 241);
		REQUIRE(ironos_net_poll(9999) < 0, 242);
		probe_argv[0] = start->execfn;
		probe_argv[1] = "netserver";
		probe_argv[2] = 0;
		{
			unsigned int ncode = 0;
			long np = ironos_spawn(start->execfn, probe_argv);

			REQUIRE(np > 0, 228);
			REQUIRE(ironos_wait(np, &ncode) == np, 229);
			REQUIRE(ncode == 0, 230);
		}
		REQUIRE(ironos_net_close(lfd) == 0, 231);
		put_text("sysprobe: net listen/accept ok\n");
	}

	{
		struct ironos_stat st;
		char byte = 0;
		long fd = ironos_file_open("/sp-trunc.txt",
					   IRONOS_OPEN_READ | IRONOS_OPEN_WRITE |
					   IRONOS_OPEN_CREATE | IRONOS_OPEN_TRUNC);

		REQUIRE(fd >= 0, 232);
		REQUIRE(ironos_file_write(fd, "abcdef", 6) == 6, 233);
		REQUIRE(ironos_ftruncate(fd, 3) == 0, 234);
		REQUIRE(ironos_fstat(fd, &st) == 0 && st.size == 3, 235);
		REQUIRE(ironos_file_seek(fd, 0, IRONOS_SEEK_END) == 3, 236);
		REQUIRE(ironos_file_read(fd, &byte, 1) == 0, 237);
		REQUIRE(ironos_ftruncate(9999, 1) < 0, 238);
		REQUIRE(ironos_file_close(fd) == 0, 239);
		REQUIRE(ironos_unlink("/sp-trunc.txt") == 0, 240);
		put_text("sysprobe: ftruncate ok\n");
	}

	{
		char *alt_argv[3];
		unsigned int acode = 0;
		long ap;

		alt_argv[0] = start->execfn;
		alt_argv[1] = "sigalt";
		alt_argv[2] = 0;
		ap = ironos_spawn(start->execfn, alt_argv);
		REQUIRE(ap > 0, 213);
		REQUIRE(ironos_wait(ap, &acode) == ap, 214);
		REQUIRE(acode == 0, 215);
		put_text("sysprobe: sigaltstack SA_ONSTACK ok\n");
	}

	put_text("sysprobe: PASS\n");
	ironos_exit();
}