/* SPDX-License-Identifier: GPL-2.0 */
#include "posix_probe.h"

static int (*dl_tls_get)(void);
static void (*dl_tls_set)(int);

static void *dl_tls_worker(void *arg)
{
	int *ok = arg;

	*ok = 1;
	if (!dl_tls_get || !dl_tls_set)
		return 0;
	if (dl_tls_get() != 0x123)
		return 0;
	dl_tls_set(0x888);
	if (dl_tls_get() != 0x888)
		return 0;
	*ok = 2;
	return 0;
}

void test_dirfd_at(void)
{
	struct stat st;
	struct dirent *de;
	char cwd[256];
	char buf[16];
	int d, fd, dfd, n;
	DIR *dir;

	(void)mkdir("/iron/work/dtest", 0755);
	(void)mkdir("/iron/work/dtest/sub", 0755);
	d = open("/iron/work/dtest", O_RDONLY | O_DIRECTORY);
	CHECK(d >= 0, 642, "open O_DIRECTORY");
	CHECK(fstat(d, &st) == 0 && S_ISDIR(st.st_mode), 643, "fstat dir fd");
	fd = openat(d, "child.txt", O_CREAT | O_WRONLY | O_TRUNC);
	CHECK(fd >= 0 && write(fd, "relative", 8) == 8, 644, "openat create");
	close(fd);
	CHECK(fchmodat(d, "child.txt", 0640, 0) == 0, 645, "fchmodat dirfd");
	CHECK(utimensat(d, "child.txt", 0, 0) == 0, 646, "utimensat dirfd");
	fd = openat(d, "sub/../child.txt", O_RDONLY);
	n = fd >= 0 ? (int)read(fd, buf, sizeof(buf)) : -1;
	if (fd >= 0)
		close(fd);
	CHECK(n == 8 && memcmp(buf, "relative", 8) == 0, 647,
	      "openat dotdot");
	dfd = openat(d, "sub", O_RDONLY | O_DIRECTORY);
	CHECK(dfd >= 0, 648, "openat subdir");
	CHECK(fchdir(dfd) == 0 && getcwd(cwd, sizeof(cwd)) &&
	      strcmp(cwd, "/iron/work/dtest/sub") == 0, 649, "fchdir dirfd");
	CHECK(chdir("/iron/work") == 0, 650, "chdir back");
	close(dfd);
	dir = fdopendir(d);
	CHECK(dir != 0 && dirfd(dir) == d, 651, "fdopendir dirfd");
	n = 0;
	if (dir) {
		while ((de = readdir(dir)) != 0)
			if (strcmp(de->d_name, "child.txt") == 0)
				n = 1;
		CHECK(n == 1, 652, "readdir child");
		CHECK(closedir(dir) == 0, 653, "closedir");
	}
	CHECK(fcntl(d, F_GETFL) < 0, 654, "closedir closes fd");
	fd = open("/iron/work/dtest", O_RDONLY);
	CHECK(fd >= 0, 655, "open dir readonly");
	if (fd >= 0) {
		dfd = dirfd(fdopendir(fd));

		CHECK(fstatat(dfd, "child.txt", &st, 0) == 0 && st.st_size == 8, 658,
		      "fstatat child");
		CHECK(mkdirat(dfd, "newdir", 0755) == 0 &&
		      faccessat(dfd, "newdir", F_OK, 0) == 0, 659,
		      "mkdirat faccessat");
		CHECK(renameat(dfd, "child.txt", dfd, "newdir/moved.txt") == 0 &&
		      fstatat(dfd, "newdir/moved.txt", &st, 0) == 0 &&
		      st.st_size == 8, 660, "renameat");
		CHECK(unlinkat(dfd, "newdir/moved.txt", 0) == 0, 656,
		      "unlinkat file");
		CHECK(unlinkat(dfd, "newdir", AT_REMOVEDIR) == 0, 661,
		      "unlinkat newdir");
		CHECK(unlinkat(dfd, "sub", AT_REMOVEDIR) == 0, 657,
		      "unlinkat rmdir");
	}
	(void)fd;
	(void)rmdir("/iron/work/dtest");
	printf("posix_probe: dirfd and *at ok\n");
}

void test_timerfd(void)
{
	struct itimerspec its, cur;
	struct pollfd pfd;
	uint64_t exp = 0;
	struct timespec req = { 0, 20000000L };
	int tfd = timerfd_create(CLOCK_MONOTONIC, TFD_CLOEXEC);
	int nbfd;

	CHECK(tfd >= 0, 671, "timerfd create");
	memset(&its, 0, sizeof(its));
	its.it_value.tv_nsec = 30000000L;
	CHECK(timerfd_settime(tfd, 0, &its, 0) == 0, 672, "timerfd settime");
	pfd.fd = tfd;
	pfd.events = POLLIN;
	pfd.revents = 0;
	CHECK(poll(&pfd, 1, 0) == 0, 673, "timerfd poll early");
	pfd.revents = 0;
	CHECK(poll(&pfd, 1, 2000) == 1 && (pfd.revents & POLLIN), 674,
	      "timerfd poll ready");
	CHECK(read(tfd, &exp, sizeof(exp)) == 8 && exp >= 1, 675,
	      "timerfd read expiry");
	pfd.revents = 0;
	CHECK(poll(&pfd, 1, 0) == 0, 676, "timerfd poll drained");
	memset(&its, 0, sizeof(its));
	its.it_value.tv_nsec = 5000000L;
	its.it_interval.tv_nsec = 5000000L;
	CHECK(timerfd_settime(tfd, 0, &its, 0) == 0, 677,
	      "timerfd periodic arm");
	(void)nanosleep(&req, 0);
	exp = 0;
	CHECK(read(tfd, &exp, sizeof(exp)) == 8 && exp >= 1, 678,
	      "timerfd periodic read");
	CHECK(timerfd_gettime(tfd, &cur) == 0 &&
	      cur.it_interval.tv_nsec == 5000000L, 679, "timerfd gettime");
	nbfd = timerfd_create(CLOCK_REALTIME, TFD_NONBLOCK);
	CHECK(nbfd >= 0, 680, "timerfd nonblock");
	exp = 0;
	CHECK(read(nbfd, &exp, sizeof(exp)) < 0 && errno == EAGAIN, 681,
	      "timerfd nonblock empty");
	close(nbfd);
	close(tfd);
	CHECK(read(tfd, &exp, sizeof(exp)) < 0 && errno == EBADF, 682,
	      "timerfd closed");
	printf("posix_probe: timerfd ok\n");
}

void test_clock_nanosleep(void)
{
	struct timespec req = { 0, 4000000L };
	struct timespec abs;

	CHECK(clock_nanosleep(CLOCK_MONOTONIC, 0, &req, 0) == 0, 668,
	      "clock_nanosleep relative");
	(void)clock_gettime(CLOCK_MONOTONIC, &abs);
	abs.tv_nsec += 4000000L;
	if (abs.tv_nsec >= 1000000000L) {
		abs.tv_sec++;
		abs.tv_nsec -= 1000000000L;
	}
	CHECK(clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &abs, 0) == 0,
	      669, "clock_nanosleep absolute");
	CHECK(clock_nanosleep(99, 0, &req, 0) == EINVAL, 670,
	      "clock_nanosleep clock");
	printf("posix_probe: clock_nanosleep ok\n");
}

static __thread int tls_probe_val = 11;
static __thread int tls_probe_zero;

static void *tls_probe_worker(void *arg)
{
	int *seen = arg;

	seen[0] = tls_probe_val;
	seen[1] = tls_probe_zero;
	tls_probe_val = 99;
	tls_probe_zero = 7;
	return 0;
}

void test_tls_main(void)
{
	pthread_t th;
	int seen[2] = { 0, 0 };

	CHECK(tls_probe_val == 11 && tls_probe_zero == 0, 662,
	      "main TLS initial");
	tls_probe_val = 23;
	tls_probe_zero = 5;
	CHECK(tls_probe_val == 23 && tls_probe_zero == 5, 663,
	      "main TLS write");
	CHECK(pthread_create(&th, 0, tls_probe_worker, seen) == 0, 664,
	      "TLS thread create");
	CHECK(pthread_join(th, 0) == 0, 665, "TLS thread join");
	CHECK(seen[0] == 11 && seen[1] == 0, 666, "thread TLS initial");
	CHECK(tls_probe_val == 23 && tls_probe_zero == 5, 667,
	      "main TLS isolated");
	printf("posix_probe: tls main ok\n");
}

void test_udp_socket(void)
{
	struct sockaddr_in dst, from, local;
	socklen_t flen, llen;
	struct timeval tv = { 3, 0 };
	char buf[32];
	ssize_t n;
	int fd = socket(AF_INET, SOCK_DGRAM, 0);

	CHECK(fd >= 0, 633, "udp socket");
	(void)setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
	memset(&dst, 0, sizeof(dst));
	dst.sin_family = AF_INET;
	dst.sin_port = htons(8021);
	CHECK(inet_pton(AF_INET, "10.0.2.2", &dst.sin_addr) == 1, 634,
	      "udp peer address");
	CHECK(sendto(fd, "udp-echo", 8, 0, (struct sockaddr *)&dst,
		     sizeof(dst)) == 8, 635, "udp sendto");
	flen = sizeof(from);
	memset(&from, 0, sizeof(from));
	n = recvfrom(fd, buf, sizeof(buf), 0, (struct sockaddr *)&from, &flen);
	CHECK(n == 8 && memcmp(buf, "udp-echo", 8) == 0, 636,
	      "udp recvfrom");
	CHECK(from.sin_family == AF_INET && ntohs(from.sin_port) == 8021, 637,
	      "udp source port");
	llen = sizeof(local);
	memset(&local, 0, sizeof(local));
	CHECK(getsockname(fd, (struct sockaddr *)&local, &llen) == 0 &&
	      ntohs(local.sin_port) != 0, 638, "udp getsockname");
	CHECK(connect(fd, (struct sockaddr *)&dst, sizeof(dst)) == 0, 639,
	      "udp connect");
	CHECK(send(fd, "connected", 9, 0) == 9, 640, "udp send");
	n = recv(fd, buf, sizeof(buf), 0);
	CHECK(n == 9 && memcmp(buf, "connected", 9) == 0, 641,
	      "udp recv");
	close(fd);
	printf("posix_probe: udp socket ok\n");
}

void test_sigsetjmp(void)
{
	sigjmp_buf jb;
	sigset_t set, old, cur;
	int r;

	sigemptyset(&set);
	sigaddset(&set, SIGUSR2);
	CHECK(sigprocmask(SIG_BLOCK, &set, &old) == 0, 630, "sigsetjmp block");
	r = sigsetjmp(jb, 1);
	if (r == 0) {
		sigprocmask(SIG_UNBLOCK, &set, 0);
		siglongjmp(jb, 7);
	}
	sigprocmask(SIG_BLOCK, 0, &cur);
	CHECK(r == 7 && sigismember(&cur, SIGUSR2) == 1, 631,
	      "siglongjmp restores mask");
	CHECK(sigprocmask(SIG_SETMASK, &old, 0) == 0, 632,
	      "sigsetjmp restore old");
	printf("posix_probe: sigsetjmp ok\n");
}

void test_wchar(void)
{
	wchar_t buf[64];
	wchar_t *end;
	char mb[16];
	mbstate_t st;
	const char *cs;
	const wchar_t *ws;
	char16_t c16;
	char32_t c32;

	wcscpy(buf, L"hello");
	CHECK(wcscat(buf, L" world") == buf && wcslen(buf) == 11 &&
	      wcscmp(buf, L"hello world") == 0, 610, "wcscpy cat len cmp");
	CHECK(wcschr(buf, L'w') == buf + 6 && wcsrchr(buf, L'l') == buf + 9 &&
	      wcsstr(buf, L"lo w") == buf + 3, 611, "wcschr rchr str");
	CHECK(wcsspn(L"aaabx", L"ab") == 4 && wcscspn(L"xyzab", L"ab") == 3 &&
	      wcspbrk(L"xyzab", L"ba")[0] == 'a', 612, "wcsspn cspn pbrk");
	CHECK(wcscasecmp(L"HeLLo", L"hello") == 0 && wcsncasecmp(L"ABx", L"aby", 2) == 0,
	      613, "wcscasecmp");
	CHECK(wcstol(L"  -123x", &end, 10) == -123 && *end == 'x', 614,
	      "wcstol");
	CHECK(wcstoul(L"0xff!", &end, 0) == 255 && *end == '!', 615,
	      "wcstoul");
	wcscpy(buf, L"1.5e2");
	CHECK(wcstod(buf, &end) == 150.0 && *end == 0, 616, "wcstod");
	CHECK(swprintf(buf, 64, L"n=%d", 42) == 4 && wcscmp(buf, L"n=42") == 0,
	      617, "swprintf");

	memset(&st, 0, sizeof(st));
	CHECK(mbrtowc(buf, "\xe4\xb8\xad", 3, &st) == 3 && buf[0] == 0x4e2d,
	      618, "mbrtowc utf8");
	CHECK(wcrtomb(mb, 0x4e2d, 0) == 3 && memcmp(mb, "\xe4\xb8\xad", 3) == 0,
	      619, "wcrtomb utf8");
	cs = "a\xe4\xb8\xad" "z";
	CHECK(mbsrtowcs(buf, &cs, 8, 0) == 3 && buf[1] == 0x4e2d &&
	      buf[2] == 'z' && cs == 0, 620, "mbsrtowcs");
	ws = buf;
	memset(mb, 0, sizeof(mb));
	CHECK(wcsrtombs(mb, &ws, sizeof(mb), 0) == 5 &&
	      memcmp(mb, "a\xe4\xb8\xadz", 5) == 0 && ws == 0, 621,
	      "wcsrtombs");
	CHECK(mbrtoc32(&c32, "\xe4\xb8\xad", 3, 0) == 3 && c32 == 0x4e2d,
	      622, "mbrtoc32");
	CHECK(c32rtomb(mb, 0x4e2d, 0) == 3 && memcmp(mb, "\xe4\xb8\xad", 3) == 0,
	      623, "c32rtomb");
	CHECK(mbrtoc16(&c16, "\xe4\xb8\xad", 3, 0) == 3 && c16 == 0x4e2d,
	      624, "mbrtoc16");
	CHECK(iswalpha(L'A') && !iswalpha(L'1') && towupper(L'a') == L'A' &&
	      iswspace(L'\t') && iswctype(L'7', wctype("digit")), 625,
	      "wctype");
	{
		wchar_t tok[16], *save = 0;

		wcscpy(tok, L" a,b,,c ");
		CHECK(wcstok(tok, L" ,", &save) != 0 &&
		      wcscmp(wcstok(0, L" ,", &save), L"b") == 0 &&
		      wcscmp(wcstok(0, L" ,", &save), L"c") == 0, 626,
		      "wcstok");
	}
	printf("posix_probe: wchar ok\n");
}

void test_dlopen(void)
{
	void *h;
	int (*add)(int, int);
	int (*dep)(int, int);
	int (*host)(void);
	int *val;
	void *self;
	pthread_t tid;
	int worker_state = 0;
	void *worker_ret = 0;

	h = dlopen("libdlprobe.mexi", RTLD_NOW);
	if (!h) {
		put_text("posix_probe: dlopen failed: ");
		put_text(dlerror());
		put_text("\n");
		fail(400, "dlopen");
	}
	add = (int (*)(int, int))dlsym(h, "dlprobe_add");
	CHECK(add && add(20, 22) == 42, 401, "dlsym add");
	val = (int *)dlsym(h, "dlprobe_value");
	CHECK(val && *val == 0x55, 402, "dl constructor");
	dep = (int (*)(int, int))dlsym(h, "dlprobe_use_dep");
	CHECK(dep && dep(6, 7) == 42, 403, "dl dependency");
	host = (int (*)(void))dlsym(h, "dlprobe_call_host");
	CHECK(host && host() == 1234, 404, "dl host symbol");
	CHECK(dlsym(h, "dlprobe_missing") == 0 && dlerror() != 0, 405,
	      "dlsym missing");
	dl_tls_get = (int (*)(void))dlsym(h, "dlprobe_tls_get");
	dl_tls_set = (void (*)(int))dlsym(h, "dlprobe_tls_set");
	CHECK(dl_tls_get && dl_tls_set && dl_tls_get() == 0x123, 406,
	      "dl tls init");
	dl_tls_set(0x777);
	CHECK(dl_tls_get() == 0x777, 407, "dl tls set");
	CHECK(pthread_create(&tid, 0, dl_tls_worker, &worker_state) == 0,
	      408, "dl tls thread");
	CHECK(pthread_join(tid, &worker_ret) == 0 && worker_state == 2 &&
	      worker_ret == 0, 409, "dl tls thread join");
	CHECK(dl_tls_get() == 0x777, 410, "dl tls isolation");
	CHECK(dlopen("/iron/libs/libdlprobe.mexi", RTLD_NOW) == h, 411,
	      "dlopen cached");
	CHECK(dlclose(h) == 0 && dlclose(h) == 0, 412, "dlclose");
	self = dlopen(0, RTLD_NOW);
	CHECK(self != 0, 413, "dlopen self");
	host = (int (*)(void))dlsym(self, "posix_host_symbol");
	CHECK(host && host() == 1234, 414, "dlsym self");
	CHECK(dlsym(RTLD_DEFAULT, "posix_host_symbol") ==
	      (void *)posix_host_symbol, 415, "dlsym default");
	CHECK(dlclose(self) == 0, 416, "dlclose self");
	printf("posix_probe: dlopen ok\n");
}
