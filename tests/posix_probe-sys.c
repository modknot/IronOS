/* SPDX-License-Identifier: GPL-2.0 */
#include "posix_probe.h"

void test_signals(void)
{
	sigset_t set, old;
	struct timespec ts = { 0, 1000000L };
	int i;

	sig1_hits = 0;
	sig2_hits = 0;
	CHECK(signal(SIGUSR1, on_sig1) != SIG_ERR, 130, "signal usr1");
	CHECK(raise(SIGUSR1) == 0, 131, "raise usr1");
	for (i = 0; i < 50 && !sig1_hits; i++)
		nanosleep(&ts, 0);
	CHECK(sig1_hits == 1, 132, "handler usr1");

	CHECK(signal(SIGUSR2, on_sig2) != SIG_ERR, 133, "signal usr2");
	CHECK(sigemptyset(&set) == 0, 134, "emptyset");
	CHECK(sigaddset(&set, SIGUSR2) == 0, 135, "addset");
	CHECK(sigismember(&set, SIGUSR2) == 1, 136, "ismember");
	CHECK(sigprocmask(SIG_BLOCK, &set, &old) == 0, 137, "block usr2");
	CHECK(raise(SIGUSR2) == 0, 138, "raise blocked");
	for (i = 0; i < 20; i++)
		nanosleep(&ts, 0);
	CHECK(sig2_hits == 0, 139, "blocked not delivered");
	CHECK(sigprocmask(SIG_UNBLOCK, &set, 0) == 0, 140, "unblock usr2");
	for (i = 0; i < 50 && !sig2_hits; i++)
		nanosleep(&ts, 0);
	CHECK(sig2_hits == 1, 141, "handler usr2");

	{
		char *alt = mmap(0, 65536, PROT_READ | PROT_WRITE,
				 MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
		stack_t ss, oldss;
		struct sigaction act, oldact;

		CHECK(alt != MAP_FAILED, 142, "alt stack mmap");
		ss.ss_sp = alt;
		ss.ss_flags = 0;
		ss.ss_size = 65536;
		CHECK(sigaltstack(&ss, &oldss) == 0, 143, "sigaltstack set");
		memset(&act, 0, sizeof(act));
		act.sa_sigaction = on_siginfo;
		act.sa_flags = SA_SIGINFO | SA_ONSTACK;
		siginfo_hits = 0;
		siginfo_sp = 0;
		siginfo_uc = 0;
		siginfo_alt_base = (uintptr_t)alt;
		siginfo_alt_size = 65536;
		CHECK(sigaction(SIGUSR1, &act, &oldact) == 0, 144,
		      "sigaction siginfo");
		CHECK(raise(SIGUSR1) == 0, 145, "raise siginfo");
		for (i = 0; i < 50 && !siginfo_hits; i++)
			nanosleep(&ts, 0);
		CHECK(siginfo_hits == 1 && siginfo_signo == SIGUSR1 &&
		      siginfo_sp >= siginfo_alt_base &&
		      siginfo_sp < siginfo_alt_base + siginfo_alt_size &&
		      siginfo_uc != 0, 146, "siginfo on alt stack");
		CHECK(sigaction(SIGUSR1, &oldact, 0) == 0, 147,
		      "sigaction restore");
		ss.ss_flags = SS_DISABLE;
		ss.ss_sp = 0;
		ss.ss_size = 0;
		CHECK(sigaltstack(&ss, &oldss) == 0, 148, "sigaltstack off");
		CHECK(munmap(alt, 65536) == 0, 149, "alt stack munmap");
	}
	puts("posix_probe: signals ok");
}

void test_posix_spawn(void)
{
	posix_spawn_file_actions_t fa;
	posix_spawnattr_t at;
	char *argv[3];
	pid_t pid = 0;
	int status = 0;
	int rc;

	argv[0] = (char *)"posixprobe";
	argv[1] = (char *)"child";
	argv[2] = 0;
	CHECK(posix_spawnattr_init(&at) == 0 &&
	      posix_spawnattr_setflags(&at, 0) == 0, 683, "spawnattr init");
	CHECK(posix_spawn_file_actions_init(&fa) == 0, 684,
	      "file actions init");
	rc = posix_spawn(&pid, "/iron/work/posixprobe.mexi", &fa, &at, argv, 0);
	CHECK(rc == 0 && pid > 0, 685, "posix_spawn");
	CHECK(waitpid(pid, &status, 0) == pid, 686, "posix_spawn wait");
	CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 42, 687,
	      "posix_spawn status");
	CHECK(posix_spawnp(&pid, "missing-ironos-prog", 0, 0, argv, 0) == ENOENT,
	      688, "posix_spawnp missing");
	(void)posix_spawn_file_actions_destroy(&fa);
	(void)posix_spawnattr_destroy(&at);
	printf("posix_probe: posix_spawn ok\n");
}

void test_lock_query(void)
{
	struct flock fl;
	char *argv[3];
	pid_t pid = 0;
	int status = 0;
	int fd;
	int i;
	int seen = 0;

	fd = open(FILE_DIR, O_RDWR | O_CREAT, 0644);
	CHECK(fd >= 3, 689, "lock query open");
	argv[0] = (char *)"posixprobe";
	argv[1] = (char *)"lockchild";
	argv[2] = 0;
	CHECK(posix_spawn(&pid, "/iron/work/posixprobe.mexi", 0, 0, argv,
			  0) == 0 && pid > 0, 690, "spawn lock child");
	memset(&fl, 0, sizeof(fl));
	fl.l_type = F_WRLCK;
	fl.l_whence = SEEK_SET;
	for (i = 0; i < 100; i++) {
		CHECK(fcntl(fd, F_GETLK, &fl) == 0, 691, "fcntl getlk query");
		if (fl.l_type == F_WRLCK) {
			seen = 1;
			break;
		}
		{
			struct timespec ts = { 0, 10000000 };

			nanosleep(&ts, 0);
		}
		memset(&fl, 0, sizeof(fl));
		fl.l_type = F_WRLCK;
		fl.l_whence = SEEK_SET;
	}
	CHECK(seen && fl.l_pid == pid, 692, "getlk sees child write lock");
	CHECK(fcntl(fd, F_SETLK, &fl) == -1 && errno == EAGAIN, 693,
	      "setlk conflicts with child");
	fl.l_type = F_RDLCK;
	CHECK(fcntl(fd, F_GETLK, &fl) == 0 && fl.l_type == F_WRLCK &&
	      fl.l_pid == pid, 694, "getlk read conflicts with write");
	CHECK(waitpid(pid, &status, 0) == pid && WIFEXITED(status) &&
	      WEXITSTATUS(status) == 43, 695, "lock child wait");
	fl.l_type = F_WRLCK;
	CHECK(fcntl(fd, F_GETLK, &fl) == 0 && fl.l_type == F_UNLCK, 696,
	      "getlk after child exit");
	close(fd);
	printf("posix_probe: lock query ok\n");
}

void test_auxv_phdr(void)
{
	unsigned long phdr = getauxval(AT_PHDR);
	unsigned long entry = getauxval(AT_ENTRY);

	CHECK(phdr != 0 && entry != 0 && entry >= phdr, 697, "auxv phdr entry");
	CHECK(getauxval(AT_PHENT) == 56 && getauxval(AT_PHNUM) > 0 &&
	      getauxval(AT_PHNUM) < 64, 698, "auxv phdr count");
	CHECK(phdr >= ironos_program_base &&
	      phdr < ironos_program_base + 1024 * 1024, 699,
	      "auxv phdr in image");
	printf("posix_probe: auxv phdr ok\n");
}

void test_madvise(void)
{
	unsigned char *p;
	size_t len = 8192;
	int i;

	p = mmap(0, len, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS,
		 -1, 0);
	CHECK(p != MAP_FAILED, 700, "madvise mmap");
	CHECK(madvise(p, len, MADV_WILLNEED) == 0, 701, "madvise willneed");
	for (i = 0; i < (int)len; i++)
		p[i] = (unsigned char)(i * 7 + 1);
	CHECK(p[0] == 1 && p[4097] == (unsigned char)((4097 * 7 + 1) & 0xff),
	      702, "madvise touch");
	CHECK(madvise(p, len, MADV_DONTNEED) == 0, 703, "madvise dontneed");
	CHECK(p[0] == 0 && p[4097] == 0, 704, "madvise zero refill");
	CHECK(madvise(p, len, 99) == -1 && errno == EINVAL, 705,
	      "madvise bad advice");
	CHECK(munmap(p, len) == 0, 706, "madvise munmap");
	printf("posix_probe: madvise ok\n");
}

void test_extra_compat(void)
{
	unsigned char rnd[16];
	unsigned char a[8];
	unsigned char b[8];
	char buf[8];
	char *q;
	size_t i;

	CHECK(getentropy(rnd, sizeof(rnd)) == 0, 707, "getentropy");
	CHECK(getentropy(rnd, 257) == -1 && errno == EIO, 708,
	      "getentropy limit");
	q = reallocarray(0, 4, sizeof(int));
	CHECK(q != 0, 709, "reallocarray alloc");
	q = reallocarray(q, 8, sizeof(int));
	CHECK(q != 0 && reallocarray(q, (size_t)-1, 2) == 0 &&
	      errno == ENOMEM, 710, "reallocarray overflow");
	free(q);
	CHECK(strlcpy(buf, "hello", sizeof(buf)) == 5 &&
	      strcmp(buf, "hello") == 0, 711, "strlcpy");
	CHECK(strlcat(buf, " world", sizeof(buf)) == 11 &&
	      strcmp(buf, "hello w") == 0, 712, "strlcat");
	memset(a, 1, sizeof(a));
	b[0] = 1; b[1] = 2; b[2] = 3; b[3] = 4;
	CHECK(memmem(a, sizeof(a), b, 4) == 0, 713, "memmem absent");
	memcpy(a + 3, b, 4);
	CHECK(memmem(a, sizeof(a), b, 4) == a + 3, 714, "memmem found");
	explicit_bzero(buf, sizeof(buf));
	for (i = 0; i < sizeof(buf); i++)
		CHECK(buf[i] == 0, 715, "explicit_bzero");
	printf("posix_probe: extra compat ok\n");
}

void test_unix_socketpair(void)
{
	int sv[2];
	char buf[16];
	struct pollfd pfd;

	CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0 && sv[0] >= 3 &&
	      sv[1] >= 3 && sv[0] != sv[1], 716, "unix socketpair");
	CHECK(socketpair(AF_INET, SOCK_STREAM, 0, sv) == -1 &&
	      errno == EAFNOSUPPORT, 717, "socketpair bad domain");
	CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0, 718,
	      "unix socketpair reopen");
	CHECK(write(sv[0], "ping", 4) == 4, 719, "unix pair write");
	memset(buf, 0, sizeof(buf));
	CHECK(read(sv[1], buf, sizeof(buf)) == 4 &&
	      memcmp(buf, "ping", 4) == 0, 720, "unix pair read");
	pfd.fd = sv[0];
	pfd.events = POLLIN;
	pfd.revents = 0;
	CHECK(poll(&pfd, 1, 0) == 0, 721, "unix pair poll empty");
	CHECK(write(sv[1], "pong", 4) == 4, 722, "unix pair reply");
	CHECK(poll(&pfd, 1, 1000) == 1 && (pfd.revents & POLLIN), 723,
	      "unix pair poll data");
	CHECK(fcntl(sv[0], F_SETFL, O_NONBLOCK) == 0, 724, "unix pair nonblock");
	CHECK(recv(sv[0], buf, sizeof(buf), 0) == 4 &&
	      memcmp(buf, "pong", 4) == 0, 725, "unix pair recv");
	CHECK(recv(sv[0], buf, sizeof(buf), 0) == -1 && errno == EAGAIN, 726,
	      "unix pair eagain");
	CHECK(shutdown(sv[0], SHUT_WR) == 0, 727, "unix pair shutdown wr");
	CHECK(read(sv[1], buf, sizeof(buf)) == 0, 728, "unix pair eof");
	CHECK(send(sv[0], "x", 1, 0) == -1 && errno == EPIPE, 729,
	      "unix pair send after shutdown");
	CHECK(close(sv[0]) == 0 && close(sv[1]) == 0, 730, "unix pair close");
	printf("posix_probe: unix socketpair ok\n");
}

void test_procfs(void)
{
	char buf[512];
	int fd;
	ssize_t n;
	long cpus;

	cpus = sysconf(_SC_NPROCESSORS_ONLN);
	CHECK(cpus >= 1 && cpus <= 16, 731, "sysconf cpu online");
	CHECK(sysconf(_SC_NPROCESSORS_CONF) == cpus, 732, "sysconf cpu conf");
	fd = open("/proc/meminfo", O_RDONLY);
	CHECK(fd >= 0, 733, "open proc meminfo");
	memset(buf, 0, sizeof(buf));
	n = read(fd, buf, sizeof(buf) - 1);
	close(fd);
	CHECK(n > 0 && strstr(buf, "MemTotal:") && strstr(buf, "MemAvailable:"),
	      734, "read proc meminfo");
	fd = open("/proc/cpuinfo", O_RDONLY);
	CHECK(fd >= 0, 735, "open proc cpuinfo");
	memset(buf, 0, sizeof(buf));
	n = read(fd, buf, sizeof(buf) - 1);
	close(fd);
	CHECK(n > 0 && strstr(buf, "processor") && strstr(buf, "flags"),
	      736, "read proc cpuinfo");
	fd = open("/proc/self/status", O_RDONLY);
	CHECK(fd >= 0, 737, "open proc self status");
	memset(buf, 0, sizeof(buf));
	n = read(fd, buf, sizeof(buf) - 1);
	close(fd);
	CHECK(n > 0 && strstr(buf, "Pid:") && strstr(buf, "VmRSS:"), 738,
	      "read proc self status");
	fd = open("/proc/self/maps", O_RDONLY);
	CHECK(fd >= 0, 739, "open proc self maps");
	memset(buf, 0, sizeof(buf));
	n = read(fd, buf, sizeof(buf) - 1);
	close(fd);
	CHECK(n > 0 && strstr(buf, "[stack]") && strstr(buf, "r-xp"),
	      740, "read proc self maps");
	fd = open("/proc/self/stat", O_RDONLY);
	CHECK(fd >= 0, 741, "open proc self stat");
	memset(buf, 0, sizeof(buf));
	n = read(fd, buf, sizeof(buf) - 1);
	close(fd);
	CHECK(n > 0 && strstr(buf, ") R "), 742, "read proc self stat");
	printf("posix_probe: procfs ok\n");
}

void test_proc_exe(void)
{
	char buf[256];
	ssize_t n;
	unsigned long execfn;

	n = readlink("/proc/self/exe", buf, sizeof(buf) - 1);
	CHECK(n > 0, 743, "readlink proc exe");
	buf[n] = 0;
	CHECK(buf[0] == '/' && strstr(buf, "posixprobe"), 744,
	      "proc exe path");
	CHECK(readlink("/proc/self/maps", buf, sizeof(buf)) == -1 &&
	      errno == EINVAL, 745, "readlink non-link");
	execfn = getauxval(AT_EXECFN);
	CHECK(execfn && strstr((const char *)execfn, "posixprobe"), 746,
	      "auxv execfn");
	printf("posix_probe: proc exe ok\n");
}

void test_mmap_extra(void)
{
	char *p;
	char *q;
	char page[4096];
	int fd;
	struct stat st;

	memset(page, '.', sizeof(page));
	memcpy(page, "01234567", 8);
	fd = open("/iron/work/posix/mmap.txt", O_RDWR | O_CREAT | O_TRUNC, 0644);
	CHECK(fd >= 0 && write(fd, page, sizeof(page)) == (ssize_t)sizeof(page),
	      747, "mmap file create");
	memcpy(page, "89abcdef", 8);
	CHECK(write(fd, page, sizeof(page)) == (ssize_t)sizeof(page), 748,
	      "mmap file page2");
	close(fd);
	fd = open("/iron/work/posix/mmap.txt", O_RDONLY);
	p = mmap(NULL, 8, PROT_READ, MAP_PRIVATE, fd, 4096);
	CHECK(fd >= 0 && p != MAP_FAILED && memcmp(p, "89abcdef", 8) == 0,
	      749, "mmap file offset");
	if (p != MAP_FAILED)
		munmap(p, 8);
	close(fd);

	p = mmap(NULL, 4096, PROT_READ | PROT_WRITE,
		 MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	CHECK(p != MAP_FAILED, 750, "mremap alloc");
	p[0] = 'A';
	p[4095] = 'B';
	q = mremap(p, 4096, 8192, MREMAP_MAYMOVE);
	CHECK(q != MAP_FAILED && q[0] == 'A' && q[4095] == 'B', 751,
	      "mremap grow copy");
	if (q != MAP_FAILED) {
		q[8191] = 'C';
		CHECK(q[8191] == 'C', 752, "mremap grow access");
		munmap(q, 8192);
	}

	fd = open("/iron/work/posix/falloc.bin", O_RDWR | O_CREAT | O_TRUNC,
		  0644);
	CHECK(fd >= 0, 753, "fallocate open");
	CHECK(fallocate(fd, 0, 0, 8192) == 0, 754, "fallocate zero");
	memset(&st, 0, sizeof(st));
	CHECK(fstat(fd, &st) == 0 && st.st_size == 8192, 755,
	      "fallocate size");
	CHECK(posix_fallocate(fd, 0, 16384) == 0, 756, "posix_fallocate");
	memset(&st, 0, sizeof(st));
	CHECK(fstat(fd, &st) == 0 && st.st_size == 16384, 757,
	      "posix_fallocate size");
	CHECK(posix_fallocate(fd, -1, 10) == EINVAL, 758,
	      "posix_fallocate invalid");
	CHECK(fallocate(fd, FALLOC_FL_KEEP_SIZE, 0, 4096) == -1 &&
	      errno == EOPNOTSUPP, 759, "fallocate keep size");
	close(fd);
	unlink("/iron/work/posix/mmap.txt");
	unlink("/iron/work/posix/falloc.bin");
	printf("posix_probe: mmap extra ok\n");
}

void test_affinity(void)
{
	cpu_set_t set;
	long cpus = sysconf(_SC_NPROCESSORS_ONLN);
	int cpu;
	int count = 0;
	int cur;

	CPU_ZERO(&set);
	CHECK(sched_getaffinity(0, sizeof(set), &set) == 0, 760,
	      "sched_getaffinity");
	CHECK(CPU_ISSET(0, &set), 761, "affinity cpu0");
	if (cpus > 1)
		CHECK(CPU_ISSET(1, &set), 762, "affinity cpu1");
	for (cpu = 0; cpu < 64; cpu++)
		if (CPU_ISSET(cpu, &set))
			count++;
	CHECK(count == cpus, 763, "affinity cpu count");
	cur = sched_getcpu();
	CHECK(cur >= 0 && cur < cpus, 764, "sched_getcpu");
	printf("posix_probe: affinity ok\n");
}
