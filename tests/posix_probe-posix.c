/* SPDX-License-Identifier: GPL-2.0 */
#include "posix_probe.h"

void test_regex(void)
{
	regex_t re;
	regmatch_t m[4];
	char err[64];

	CHECK(regcomp(&re, "(ab)+c", REG_EXTENDED) == 0, 590, "regcomp ere");
	CHECK(regexec(&re, "xxababcYY", 3, m, 0) == 0 && m[0].rm_so == 2 &&
	      m[0].rm_eo == 7 && m[1].rm_so == 4 && m[1].rm_eo == 6, 591,
	      "regexec group repeat");
	CHECK(regexec(&re, "xxabcYY", 1, m, 0) == 0 && m[0].rm_so == 2 &&
	      m[0].rm_eo == 5, 592, "regexec one group");
	CHECK(regexec(&re, "abYY", 1, m, 0) == REG_NOMATCH, 593,
	      "regexec nomatch");
	regfree(&re);

	CHECK(regcomp(&re, "^foo|bar$", REG_EXTENDED) == 0, 594,
	      "regcomp alt anchor");
	CHECK(regexec(&re, "xxbar", 1, m, 0) == 0 && m[0].rm_so == 2 &&
	      m[0].rm_eo == 5, 595, "regexec alt anchor end");
	CHECK(regexec(&re, "fooYY", 1, m, 0) == 0 && m[0].rm_so == 0 &&
	      m[0].rm_eo == 3, 596, "regexec alt anchor start");
	regfree(&re);

	CHECK(regcomp(&re, "[[:digit:]]{2,3}", REG_EXTENDED) == 0, 597,
	      "regcomp class bounds");
	CHECK(regexec(&re, "ab1234", 1, m, 0) == 0 && m[0].rm_so == 2 &&
	      m[0].rm_eo == 5, 598, "regexec longest class");
	regfree(&re);

	CHECK(regcomp(&re, "\\(ab\\)*c", 0) == 0, 599, "regcomp bre");
	CHECK(regexec(&re, "ababc", 2, m, 0) == 0 && m[0].rm_so == 0 &&
	      m[0].rm_eo == 5 && m[1].rm_so == 2 && m[1].rm_eo == 4, 600,
	      "regexec bre group");
	regfree(&re);

	CHECK(regcomp(&re, "HELLO", REG_ICASE) == 0, 601, "regcomp icase");
	CHECK(regexec(&re, "say hello!", 1, m, 0) == 0 && m[0].rm_so == 4 &&
	      m[0].rm_eo == 9, 602, "regexec icase");
	regfree(&re);

	CHECK(regcomp(&re, "^b", REG_EXTENDED | REG_NEWLINE) == 0, 603,
	      "regcomp newline");
	CHECK(regexec(&re, "a\nb", 1, m, 0) == 0 && m[0].rm_so == 2 &&
	      m[0].rm_eo == 3, 604, "regexec newline anchor");
	regfree(&re);

	CHECK(regcomp(&re, "[", REG_EXTENDED) == REG_EBRACK, 605,
	      "regcomp bad bracket");
	CHECK(regerror(REG_EBRACK, 0, err, sizeof(err)) > 0 && err[0], 606,
	      "regerror");
	printf("posix_probe: regex ok\n");
}

void test_statfs_locks(void)
{
	struct statfs sfs;
	struct statvfs svfs;
	struct flock fl;
	int fd;

	CHECK(statfs("/", &sfs) == 0 && sfs.f_bsize == 4096 &&
	      sfs.f_type != 0 && sfs.f_namelen == 255, 500, "statfs root");
	CHECK(statfs("/no-such", &sfs) == -1 && errno == ENOENT, 501,
	      "statfs missing");
	CHECK(statvfs("/iron", &svfs) == 0 && svfs.f_bsize > 0 &&
	      svfs.f_frsize > 0, 502, "statvfs");
	fd = open(FILE_DIR, O_RDWR | O_CREAT, 0644);
	CHECK(fd >= 3, 503, "statfs file open");
	CHECK(fstatfs(fd, &sfs) == 0 && sfs.f_bsize > 0, 504, "fstatfs");
	CHECK(fstatvfs(fd, &svfs) == 0 && svfs.f_bsize > 0, 505, "fstatvfs");
	CHECK(fstatfs(9999, &sfs) == -1 && errno == EBADF, 506, "fstatfs bad");
	memset(&fl, 0, sizeof(fl));
	fl.l_type = F_WRLCK;
	fl.l_whence = SEEK_SET;
	fl.l_start = 0;
	fl.l_len = 0;
	CHECK(fcntl(fd, F_SETLK, &fl) == 0, 507, "fcntl setlk");
	fl.l_type = F_UNLCK;
	CHECK(fcntl(fd, F_SETLKW, &fl) == 0, 508, "fcntl unlock");
	fl.l_type = F_RDLCK;
	CHECK(fcntl(fd, F_GETLK, &fl) == 0 && fl.l_type == F_UNLCK, 509,
	      "fcntl getlk");
	fl.l_type = F_WRLCK;
	CHECK(fcntl(fd, F_GETLK, &fl) == 0 && fl.l_type == F_UNLCK, 510,
	      "fcntl getlk unlocked write");
	CHECK(flock(fd, LOCK_EX | LOCK_NB) == 0, 511, "flock ex");
	CHECK(flock(fd, LOCK_UN) == 0, 512, "flock un");
	CHECK(pathconf(FILE_DIR, _PC_NAME_MAX) == 255 &&
	      fpathconf(fd, _PC_PATH_MAX) == 4096, 513, "pathconf");
	CHECK(fchmod(fd, 0600) == 0 && fchown(fd, 0, 0) == 0, 514, "fchmod");
	CHECK(close(fd) == 0, 515, "statfs file close");
	printf("posix_probe: statfs locks ok\n");
}

void test_math(void)
{
	int e = 0;
	double ip = 0.0, f;

	CHECK(fabs(sin(M_PI / 2.0) - 1.0) < 1e-12 &&
	      fabs(cos(0.0) - 1.0) < 1e-12 &&
	      fabs(tan(M_PI / 4.0) - 1.0) < 1e-12, 480, "math trig");
	CHECK(fabs(atan2(1.0, 1.0) - M_PI / 4.0) < 1e-12 &&
	      fabs(asin(0.5) - M_PI / 6.0) < 1e-12 &&
	      fabs(acos(0.5) - M_PI / 3.0) < 1e-12, 481, "math inverse trig");
	CHECK(fabs(exp(1.0) - M_E) < 1e-14 &&
	      fabs(exp(0.0) - 1.0) < 1e-15 &&
	      exp(-1000.0) == 0.0 && isinf(exp(1000.0)), 482, "math exp");
	CHECK(fabs(log(M_E) - 1.0) < 1e-14 &&
	      fabs(log2(8.0) - 3.0) < 1e-14 &&
	      fabs(log10(1000.0) - 3.0) < 1e-13 &&
	      isnan(log(-1.0)) && isinf(log(0.0)), 483, "math log");
	CHECK(fabs(log1p(1e-9) - 1e-9) < 1e-16 &&
	      fabs(expm1(1e-9) - 1e-9) < 1e-16, 484, "math log1p expm1");
	CHECK(fabs(pow(2.0, 10.0) - 1024.0) < 1e-10 &&
	      fabs(pow(9.0, 0.5) - 3.0) < 1e-14 &&
	      fabs(pow(-2.0, 3.0) + 8.0) < 1e-12 &&
	      isnan(pow(-2.0, 0.5)) && pow(0.0, 0.0) == 1.0, 485,
	      "math pow");
	CHECK(fabs(sqrt(2.0) * sqrt(2.0) - 2.0) < 1e-15 &&
	      fabs(cbrt(27.0) - 3.0) < 1e-14 &&
	      fabs(hypot(3.0, 4.0) - 5.0) < 1e-14, 486, "math root hypot");
	CHECK(fabs(fmod(7.5, 2.0) - 1.5) < 1e-15 &&
	      fabs(fmod(-7.5, 2.0) + 1.5) < 1e-15 &&
	      fabs(remainder(7.5, 2.0) + 0.5) < 1e-15 &&
	      isnan(fmod(1.0, 0.0)), 487, "math fmod remainder");
	CHECK(floor(-1.5) == -2.0 && ceil(-1.5) == -1.0 &&
	      trunc(-1.9) == -1.0 && round(2.5) == 3.0 &&
	      rint(2.5) == 2.0 && rint(3.5) == 4.0, 488, "math rounding");
	CHECK(lround(2.5) == 3 && llrint(3.5) == 4, 489, "math lround");
	CHECK(frexp(8.0, &e) == 0.5 && e == 4 && ldexp(0.5, 4) == 8.0 &&
	      ldexp(1.0, 10) == 1024.0, 490, "math frexp ldexp");
	f = modf(-3.25, &ip);
	CHECK(ip == -3.0 && f == -0.25, 491, "math modf");
	CHECK(nextafter(1.0, 2.0) > 1.0 &&
	      nextafter(1.0, 0.0) < 1.0 &&
	      isnan(nextafter(1.0, NAN)), 492, "math nextafter");
	CHECK(fabs(sinh(1.0) - (M_E - 1.0 / M_E) / 2.0) < 1e-14 &&
	      fabs(cosh(1.0) - (M_E + 1.0 / M_E) / 2.0) < 1e-14 &&
	      fabs(tanh(1.0) - (M_E - 1.0 / M_E) / (M_E + 1.0 / M_E)) < 1e-14,
	      493, "math hyperbolic");
	CHECK(fabs(erf(0.5) - 0.5204998778130465) < 1e-7 &&
	      fabs(erfc(0.5) - 0.4795001221869535) < 1e-7, 494, "math erf");
	CHECK(fabs(tgamma(5.0) - 24.0) < 1e-11 &&
	      fabs(lgamma(5.0) - log(24.0)) < 1e-12 &&
	      isinf(tgamma(0.0)), 495, "math gamma");
	CHECK(fabsf(sinf(0.5f) - (float)sin(0.5)) < 1e-6f &&
	      fabsf(powf(2.0f, 3.0f) - 8.0f) < 1e-5f, 496, "math float");
	CHECK(isnan(sin(INFINITY)) && isinf(exp(1000.0)) &&
	      signbit(-0.0), 497, "math special");
	printf("posix_probe: math ok\n");
}

void test_ucontext(void)
{
	char *stack;
	volatile int resumed = 0;

	CHECK(sizeof(ucontext_t) == sizeof(struct ironos_ucontext), 468,
	      "ucontext size");
	CHECK(__builtin_offsetof(ucontext_t, uc_sigmask) ==
	      __builtin_offsetof(struct ironos_ucontext, uc_sigmask), 469,
	      "ucontext sigmask offset");
	stack = mmap(0, 65536, PROT_READ | PROT_WRITE,
		     MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	CHECK(stack != MAP_FAILED, 470, "ucontext stack mmap");
	memset(&uc_child, 0, sizeof(uc_child));
	memset(&uc_main, 0, sizeof(uc_main));
	uc_child.uc_stack.ss_sp = stack;
	uc_child.uc_stack.ss_size = 65536;
	uc_child.uc_link = &uc_main;
	uc_arg_value = 0;
	makecontext(&uc_child, (void (*)(void))uc_child_entry, 2, 4, 2);
	CHECK(uc_child.uc_mcontext.gregs[REG_RIP] ==
	      (uint64_t)(uintptr_t)uc_child_entry, 471, "makecontext rip");
	CHECK(swapcontext(&uc_main, &uc_child) == 0, 472, "swapcontext");
	CHECK(uc_arg_value == 402, 473, "ucontext args");
	CHECK(getcontext(&uc_main) == 0, 474, "getcontext");
	resumed = 1;
	CHECK(resumed == 1, 475, "getcontext return");
	CHECK(munmap(stack, 65536) == 0, 476, "ucontext stack munmap");
	printf("posix_probe: ucontext ok\n");
}

void test_epoll_eventfd(void)
{
	int efd, epfd;
	unsigned long long val = 7, out = 0;
	struct epoll_event ev, got[4];
	unsigned long long five = 5;

	efd = eventfd(0, EFD_NONBLOCK);
	CHECK(efd >= 3, 441, "eventfd create");
	CHECK(read(efd, &out, 8) == -1 && errno == EAGAIN, 442,
	      "eventfd read empty");
	CHECK(write(efd, &val, 8) == 8, 443, "eventfd write");
	{
		struct pollfd pfd = { efd, POLLIN, 0 };

		CHECK(poll(&pfd, 1, 0) == 1 && (pfd.revents & POLLIN), 444,
		      "eventfd poll");
	}
	CHECK(read(efd, &out, 8) == 8 && out == 7, 445, "eventfd read value");
	CHECK(read(efd, &out, 8) == -1 && errno == EAGAIN, 446,
	      "eventfd drained");

	epfd = epoll_create1(0);
	CHECK(epfd >= 3, 447, "epoll create");
	memset(&ev, 0, sizeof(ev));
	ev.events = EPOLLIN;
	ev.data.u64 = 0x123456789aULL;
	CHECK(epoll_ctl(epfd, EPOLL_CTL_ADD, efd, &ev) == 0, 448,
	      "epoll add");
	CHECK(epoll_ctl(epfd, EPOLL_CTL_ADD, efd, &ev) == -1 && errno == EEXIST,
	      449, "epoll add dup");
	CHECK(epoll_wait(epfd, got, 4, 0) == 0, 450, "epoll empty");
	CHECK(write(efd, &five, 8) == 8, 451, "eventfd write 5");
	CHECK(epoll_wait(epfd, got, 4, 100) == 1 &&
	      (got[0].events & EPOLLIN) && got[0].data.u64 == 0x123456789aULL,
	      452, "epoll ready");
	CHECK(read(efd, &out, 8) == 8 && out == 5, 453, "eventfd read 5");
	ev.events = EPOLLOUT;
	CHECK(epoll_ctl(epfd, EPOLL_CTL_MOD, efd, &ev) == 0, 454,
	      "epoll mod");
	CHECK(epoll_wait(epfd, got, 4, 0) == 1 && (got[0].events & EPOLLOUT),
	      455, "epoll mod out");
	CHECK(epoll_ctl(epfd, EPOLL_CTL_DEL, efd, 0) == 0, 456, "epoll del");
	CHECK(epoll_ctl(epfd, EPOLL_CTL_DEL, efd, 0) == -1 && errno == ENOENT,
	      457, "epoll del missing");
	CHECK(epoll_wait(epfd, got, 4, 0) == 0, 458, "epoll after del");

	{
		int efd2 = eventfd(3, EFD_SEMAPHORE | EFD_NONBLOCK);

		CHECK(efd2 >= 3, 459, "eventfd sem create");
		CHECK(read(efd2, &out, 8) == 8 && out == 1, 460,
		      "eventfd sem 1");
		CHECK(read(efd2, &out, 8) == 8 && out == 1, 461,
		      "eventfd sem 2");
		CHECK(read(efd2, &out, 8) == 8 && out == 1, 462,
		      "eventfd sem 3");
		CHECK(read(efd2, &out, 8) == -1 && errno == EAGAIN, 463,
		      "eventfd sem empty");
		CHECK(close(efd2) == 0, 464, "eventfd sem close");
	}
	{
		struct epoll_event big;
		int small = 0;

		memset(&big, 0, sizeof(big));
		big.events = EPOLLIN;
		big.data.fd = 99;
		CHECK(sizeof(big) == 12, 465, "epoll event packed size");
		(void)small;
	}
	CHECK(close(epfd) == 0, 466, "epoll close");
	CHECK(close(efd) == 0, 467, "eventfd close");
	printf("posix_probe: epoll eventfd ok\n");
}

void test_misc_compat(void)
{
	struct rlimit rl;
	cpu_set_t set;
	pthread_attr_t attr;
	void *stack_addr = 0;
	size_t stack_size = 0;
	char name[32];
	int oldstate = -1;
	unsigned char rnd[16];

	CHECK(sysconf(_SC_PAGESIZE) == 4096 && sysconf(_SC_CLK_TCK) == 100 &&
	      sysconf(_SC_OPEN_MAX) == 64, 420, "sysconf values");
	CHECK(sysconf(_SC_PHYS_PAGES) > 0 && sysconf(_SC_THREAD_STACK_MIN) == 16384,
	      421, "sysconf limits");
	CHECK(getuid() == geteuid() && getgid() == getegid(), 422,
	      "credentials");
	CHECK(getauxval(AT_PAGESZ) == 4096 && getauxval(AT_CLKTCK) == 100 &&
	      (getauxval(AT_HWCAP) & 0x04000000UL) != 0, 423, "auxv");
	CHECK(getauxval(AT_RANDOM) != 0, 424, "auxv random");
	CHECK(strcmp((const char *)(uintptr_t)getauxval(AT_PLATFORM),
		     "x86_64") == 0, 425, "auxv platform");
	CHECK(prctl(PR_SET_NAME, "ironprobe", 0, 0, 0) == 0 &&
	      prctl(PR_GET_NAME, name, 0, 0, 0) == 0 &&
	      strcmp(name, "ironprobe") == 0, 426, "prctl name");
	CHECK(prctl(PR_SET_DUMPABLE, 1, 0, 0, 0) == 0 &&
	      prctl(PR_GET_DUMPABLE, 0, 0, 0, 0) == 1, 427, "prctl dumpable");
	CHECK(getrlimit(RLIMIT_NOFILE, &rl) == 0 && rl.rlim_cur == 64, 428,
	      "getrlimit nofile");
	rl.rlim_cur = 32;
	CHECK(setrlimit(RLIMIT_NOFILE, &rl) == 0 &&
	      getrlimit(RLIMIT_NOFILE, &rl) == 0 && rl.rlim_cur == 32, 429,
	      "setrlimit nofile");
	rl.rlim_cur = 64;
	CHECK(setrlimit(RLIMIT_NOFILE, &rl) == 0, 430, "restore nofile");
	CHECK(getrlimit(RLIMIT_STACK, &rl) == 0 && rl.rlim_cur > 0, 431,
	      "getrlimit stack");
	CPU_ZERO(&set);
	CHECK(sched_getaffinity(0, sizeof(set), &set) == 0 &&
	      CPU_ISSET(0, &set) && !CPU_ISSET(1, &set), 432, "affinity");
	CHECK(sched_getcpu() == 0 && sched_get_priority_max(0) >= 0, 433,
	      "sched misc");
	CHECK(pthread_getattr_np(pthread_self(), &attr) == 0 &&
	      attr.stacksize >= 256UL * 1024UL, 434, "pthread getattr");
	CHECK(pthread_attr_getstack(&attr, &stack_addr, &stack_size) == 0 &&
	      stack_addr != 0 && stack_size >= 256UL * 1024UL, 435,
	      "pthread attr stack");
	CHECK(pthread_setname_np(pthread_self(), "probe-main") == 0 &&
	      pthread_getname_np(pthread_self(), name, sizeof(name)) == 0 &&
	      strcmp(name, "probe-main") == 0, 436, "pthread name");
	CHECK(pthread_setcancelstate(1, &oldstate) == 0 && oldstate == 0 &&
	      pthread_setcancelstate(0, &oldstate) == 0 && oldstate == 1, 437,
	      "pthread cancel state");
	CHECK(syscall(SYS_gettid) == (long)gettid(), 438, "syscall gettid");
	CHECK(syscall(SYS_getpid) == (long)getpid(), 439, "syscall getpid");
	CHECK(getrandom(rnd, sizeof(rnd), 0) == (long)sizeof(rnd), 440,
	      "getrandom");
	printf("posix_probe: misc compat ok\n");
}
