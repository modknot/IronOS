/* SPDX-License-Identifier: GPL-2.0 */
#include "posix_probe.h"

void test_uname_errno(void)
{
	struct utsname u;

	CHECK(uname(&u) == 0, 10, "uname");
	CHECK(strcmp(u.sysname, "IronOS") == 0, 11, "sysname");
	CHECK(strcmp(u.machine, "x86_64") == 0, 12, "machine");
	errno = 0;
	CHECK(open(PROBE_DIR "/missing", O_RDONLY) == -1, 13, "open missing");
	CHECK(errno == ENOENT, 14, "errno enoent");
	put_text("posix_probe: uname errno ok\n");
}

void test_files(void)
{
	char buf[16];
	struct stat st;
	int fd;

	fd = open(FILE_DIR, O_RDWR | O_CREAT | O_TRUNC, 0644);
	CHECK(fd >= 0, 20, "open create");
	CHECK(write(fd, "alpha", 5) == 5, 21, "write");
	CHECK(fsync(fd) == 0, 22, "fsync");
	CHECK(lseek(fd, 0, SEEK_SET) == 0, 23, "lseek");
	CHECK(read(fd, buf, 5) == 5 && memcmp(buf, "alpha", 5) == 0,
	      24, "read back");
	CHECK(fstat(fd, &st) == 0, 25, "fstat call");
	if (st.st_size != 5) {
		put_text("posix_probe: fstat size=");
		put_long((long)st.st_size);
		put_text(" mode=");
		put_long((long)st.st_mode);
		put_text("\n");
	}
	CHECK(st.st_size == 5, 251, "fstat size");
	CHECK(S_ISREG(st.st_mode), 252, "fstat mode");
	CHECK(close(fd) == 0, 26, "close");

	CHECK(stat(FILE_DIR, &st) == 0 && st.st_size == 5, 27, "stat");
	fd = open(FILE_DIR, O_RDONLY);
	CHECK(fd >= 0, 28, "open read");
	CHECK(read(fd, buf, 3) == 3 && memcmp(buf, "alp", 3) == 0,
	      29, "read 3");
	CHECK(lseek(fd, 0, SEEK_END) == 5, 30, "seek end");
	CHECK(close(fd) == 0, 31, "close read");

	fd = open(FILE_DIR, O_RDONLY);
	CHECK(fd >= 0, 32, "open dup");
	{
		int d = dup(fd);

		CHECK(d >= 0, 33, "dup");
		CHECK(lseek(d, 2, SEEK_SET) == 2, 34, "seek dup");
		CHECK(read(fd, buf, 2) == 2 && memcmp(buf, "ph", 2) == 0,
		      35, "shared offset");
		CHECK(lseek(fd, 0, SEEK_CUR) == 4, 36, "offset cur");
		CHECK(close(d) == 0, 37, "close dup");
	}
	CHECK(close(fd) == 0, 38, "close fd");
	fd = open(FILE_DIR, O_RDWR | O_CREAT | O_TRUNC, 0644);
	CHECK(fd >= 0, 260, "open truncate");
	CHECK(write(fd, "abcdef", 6) == 6, 261, "write 6");
	CHECK(ftruncate(fd, 3) == 0, 262, "ftruncate");
	CHECK(fstat(fd, &st) == 0 && st.st_size == 3, 263, "ftruncate size");
	CHECK(lseek(fd, 0, SEEK_SET) == 0, 264, "seek after truncate");
	{
		char a[2], b[1];
		struct iovec rv[2] = { { a, 2 }, { b, 1 } };
		struct iovec wv[2] = { { (void *)"de", 2 }, { (void *)"f", 1 } };

		CHECK(readv(fd, rv, 2) == 3 && memcmp(a, "ab", 2) == 0 && b[0] == 'c',
		      265, "readv");
		CHECK(writev(fd, wv, 2) == 3, 266, "writev");
	}
	CHECK(close(fd) == 0, 267, "close truncated");
	CHECK(stat(FILE_DIR, &st) == 0 && st.st_size == 6, 268, "writev size");
	CHECK(truncate(FILE_DIR, 2) == 0, 269, "truncate");
	CHECK(stat(FILE_DIR, &st) == 0 && st.st_size == 2, 270, "truncate size");
	put_text("posix_probe: files ok\n");
}

void test_pipe_dirs(void)
{
	int p[2];
	char buf[8];
	char cwd[128];
	struct stat st;

	CHECK(pipe(p) == 0, 40, "pipe");
	CHECK(write(p[1], "hi", 2) == 2, 41, "pipe write");
	CHECK(read(p[0], buf, 2) == 2 && memcmp(buf, "hi", 2) == 0,
	      42, "pipe read");
	CHECK(fstat(p[0], &st) == 0 && S_ISFIFO(st.st_mode), 43, "pipe fstat");
	{
		struct pollfd pfd = { p[0], POLLIN, 0 };

		CHECK(poll(&pfd, 1, 0) == 0 && pfd.revents == 0, 44,
		      "pipe poll empty");
		CHECK(write(p[1], "x", 1) == 1, 44, "pipe poll write");
		pfd.fd = p[0];
		pfd.events = POLLIN;
		CHECK(poll(&pfd, 1, 0) == 1 && (pfd.revents & POLLIN), 44,
		      "pipe poll readable");
		CHECK(read(p[0], &buf[0], 1) == 1, 44, "pipe poll drain");
	}
	CHECK(close(p[0]) == 0 && close(p[1]) == 0, 44, "pipe close");
	{
		struct pollfd pfd = { -1, POLLIN, 0 };

		CHECK(pipe(p) == 0, 44, "pipe hup create");
		CHECK(close(p[1]) == 0, 44, "pipe hup close write");
		pfd.fd = p[0];
		CHECK(poll(&pfd, 1, 0) == 1 && (pfd.revents & POLLHUP), 44,
		      "pipe poll hup");
		CHECK(close(p[0]) == 0, 44, "pipe hup close read");
	}

	(void)rmdir(SUB_DIR);
	CHECK(mkdir(SUB_DIR, 0755) == 0, 45, "mkdir");
	CHECK(stat(SUB_DIR, &st) == 0 && S_ISDIR(st.st_mode), 46, "stat dir");
	CHECK(chdir(SUB_DIR) == 0, 47, "chdir");
	CHECK(getcwd(cwd, sizeof(cwd)) && strcmp(cwd, SUB_DIR) == 0,
	      48, "getcwd");
	CHECK(chdir("/") == 0, 49, "chdir root");
	CHECK(rmdir(SUB_DIR) == 0, 50, "rmdir");
	put_text("posix_probe: pipe dirs ok\n");
}

void test_sockets(void)
{
	struct sockaddr_in in;
	struct sockaddr_in peer;
	struct sockaddr_in named;
	socklen_t len;
	struct in_addr a4;
	unsigned char a6[16];
	char text[64];
	struct pollfd pfd;
	fd_set rfds;
	struct timeval tv;
	struct addrinfo hints;
	struct addrinfo *res = 0;
	struct timeval rto = { 5, 0 };
	struct hostent *he;
	int fd;
	int lfd;
	int dfd;
	int flags;
	int sotype = 0;
	socklen_t slen = sizeof(sotype);
	char buf[256];

	CHECK(htons(0x1234) == 0x3412 && ntohs(0x3412) == 0x1234,
	      300, "htons");
	CHECK(htonl(0x01020304U) == 0x04030201U &&
	      ntohl(0x04030201U) == 0x01020304U, 301, "htonl");
	CHECK(inet_pton(AF_INET, "127.0.0.1", &a4) == 1 &&
	      a4.s_addr == 0x0100007fU, 302, "inet_pton v4");
	CHECK(inet_pton(AF_INET, "300.1.1.1", &a4) == 0, 303, "inet_pton bad");
	CHECK(inet_pton(AF_INET6, "::1", a6) == 1 && a6[0] == 0 &&
	      a6[15] == 1, 304, "inet_pton v6");
	CHECK(strcmp(inet_ntop(AF_INET, &a4, text, sizeof(text)),
		     "127.0.0.1") == 0, 305, "inet_ntop v4");
	CHECK(strcmp(inet_ntop(AF_INET6, a6, text, sizeof(text)), "::1") == 0,
	      306, "inet_ntop v6");
	CHECK(inet_addr("10.0.2.2") == 0x0202000aU, 307, "inet_addr");
	CHECK(strcmp(inet_ntoa(a4), "127.0.0.1") == 0, 308, "inet_ntoa");

	memset(&hints, 0, sizeof(hints));
	hints.ai_family = AF_INET;
	hints.ai_socktype = SOCK_STREAM;
	CHECK(getaddrinfo("10.0.2.2", "8010", &hints, &res) == 0 && res != 0,
	      309, "getaddrinfo");
	if (res) {
		struct sockaddr_in *sin = (struct sockaddr_in *)res->ai_addr;

		CHECK(sin->sin_family == AF_INET &&
		      sin->sin_addr.s_addr == inet_addr("10.0.2.2") &&
		      ntohs(sin->sin_port) == 8010 &&
		      res->ai_socktype == SOCK_STREAM, 310, "getaddrinfo addr");
		freeaddrinfo(res);
	}
	CHECK(getaddrinfo("10.0.2.2", "http", &hints, &res) == 0 && res &&
	      ntohs(((struct sockaddr_in *)res->ai_addr)->sin_port) == 80,
	      311, "getaddrinfo service");
	if (res)
		freeaddrinfo(res);
	res = 0;
	CHECK(getaddrinfo("10.0.2.2", "no-such-service-xyz", &hints, &res) ==
	      EAI_SERVICE, 580, "getaddrinfo bad service");
	{
		struct addrinfo h6;

		memset(&h6, 0, sizeof(h6));
		h6.ai_family = AF_INET6;
		h6.ai_socktype = SOCK_STREAM;
		CHECK(getaddrinfo("::1", "https", &h6, &res) == 0 && res &&
		      res->ai_family == AF_INET6 &&
		      ntohs(((struct sockaddr_in6 *)res->ai_addr)->sin6_port) ==
		      443 &&
		      ((struct sockaddr_in6 *)res->ai_addr)->sin6_addr.s6_addr[15]
		      == 1, 581, "getaddrinfo v6");
		if (res)
			freeaddrinfo(res);
		res = 0;
		memset(&h6, 0, sizeof(h6));
		h6.ai_family = AF_INET6;
		h6.ai_flags = AI_V4MAPPED;
		CHECK(getaddrinfo("1.2.3.4", "80", &h6, &res) == 0 && res &&
		      res->ai_family == AF_INET6 &&
		      ((struct sockaddr_in6 *)res->ai_addr)->sin6_addr.s6_addr[10]
		      == 0xff &&
		      ((struct sockaddr_in6 *)res->ai_addr)->sin6_addr.s6_addr[12]
		      == 1 &&
		      ((struct sockaddr_in6 *)res->ai_addr)->sin6_addr.s6_addr[15]
		      == 4, 582, "getaddrinfo v4mapped");
		if (res)
			freeaddrinfo(res);
		res = 0;
		{
			struct addrinfo hd;

			memset(&hd, 0, sizeof(hd));
			hd.ai_family = AF_INET;
			hd.ai_socktype = SOCK_DGRAM;
			hd.ai_flags = AI_PASSIVE;
			CHECK(getaddrinfo(0, "domain", &hd, &res) == 0 && res &&
			      res->ai_protocol == IPPROTO_UDP &&
			      ntohs(((struct sockaddr_in *)res->ai_addr)->sin_port)
			      == 53 &&
			      ((struct sockaddr_in *)res->ai_addr)->sin_addr.s_addr
			      == 0, 583, "getaddrinfo udp passive");
			if (res)
				freeaddrinfo(res);
			res = 0;
		}
	}
	{
		struct sockaddr_in6 sa6;
		char hbuf[64], sbuf[32];

		memset(&sa6, 0, sizeof(sa6));
		sa6.sin6_family = AF_INET6;
		sa6.sin6_port = htons(443);
		sa6.sin6_addr.s6_addr[15] = 1;
		CHECK(getnameinfo((struct sockaddr *)&sa6, sizeof(sa6),
				  hbuf, sizeof(hbuf), sbuf, sizeof(sbuf),
				  NI_NUMERICHOST | NI_NUMERICSERV) == 0 &&
		      strcmp(hbuf, "::1") == 0 && strcmp(sbuf, "443") == 0,
		      584, "getnameinfo numeric");
		CHECK(getnameinfo((struct sockaddr *)&sa6, sizeof(sa6),
				  hbuf, sizeof(hbuf), sbuf, sizeof(sbuf), 0) == 0 &&
		      strcmp(hbuf, "localhost") == 0 && strcmp(sbuf, "https") == 0,
		      585, "getnameinfo names");
		CHECK(getnameinfo((struct sockaddr *)&sa6, sizeof(sa6),
				  hbuf, 2, sbuf, sizeof(sbuf), 0) == EAI_OVERFLOW,
		      586, "getnameinfo overflow");
	}
	CHECK(gai_strerror(EAI_NONAME) != 0, 312, "gai_strerror");
	he = gethostbyname("127.0.0.1");
	CHECK(he && he->h_length == 4 &&
	      memcmp(he->h_addr, &a4, 4) == 0, 313, "gethostbyname");
	he = gethostbyname2("::1", AF_INET6);
	CHECK(he && he->h_length == 16 && he->h_addrtype == AF_INET6 &&
	      he->h_addr[15] == 1, 587, "gethostbyname2 v6");

	fd = socket(AF_INET, SOCK_STREAM, 0);
	CHECK(fd >= 3, 314, "socket");
	CHECK(getsockopt(fd, SOL_SOCKET, SO_TYPE, &sotype, &slen) == 0 &&
	      sotype == SOCK_STREAM, 315, "getsockopt type");
	CHECK(setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &rto, sizeof(rto)) == 0,
	      316, "setsockopt timeout");
	CHECK(fcntl(fd, F_GETFL) >= 0, 317, "fcntl getfl");
	dfd = dup(fd);
	CHECK(dfd >= 3 && dfd != fd, 318, "dup socket");
	CHECK(close(dfd) == 0, 319, "close dup socket");
	CHECK(close(fd) == 0, 320, "close socket");
	CHECK((fd = socket(AF_UNIX, SOCK_STREAM, 0)) >= 3 && close(fd) == 0,
	      321, "socket unix");

	lfd = socket(AF_INET, SOCK_STREAM, 0);
	CHECK(lfd >= 3, 322, "listen socket");
	memset(&in, 0, sizeof(in));
	in.sin_family = AF_INET;
	in.sin_addr.s_addr = htonl(INADDR_ANY);
	in.sin_port = 0;
	CHECK(bind(lfd, (struct sockaddr *)&in, sizeof(in)) == 0, 323, "bind");
	CHECK(listen(lfd, 4) == 0, 324, "listen");
	memset(&named, 0, sizeof(named));
	len = sizeof(named);
	CHECK(getsockname(lfd, (struct sockaddr *)&named, &len) == 0 &&
	      named.sin_family == AF_INET && ntohs(named.sin_port) != 0,
	      325, "getsockname");
	pfd.fd = lfd;
	pfd.events = POLLIN;
	CHECK(poll(&pfd, 1, 20) == 0 && pfd.revents == 0, 326, "poll idle");
	pfd.fd = 9999;
	pfd.events = POLLIN;
	CHECK(poll(&pfd, 1, 0) == 1 && (pfd.revents & POLLNVAL), 327,
	      "poll nval");
	FD_ZERO(&rfds);
	FD_SET(lfd, &rfds);
	tv.tv_sec = 0;
	tv.tv_usec = 0;
	CHECK(select(lfd + 1, &rfds, 0, 0, &tv) == 0, 328, "select idle");
	flags = fcntl(lfd, F_GETFL);
	CHECK(flags >= 0 && fcntl(lfd, F_SETFL, flags | O_NONBLOCK) == 0,
	      329, "set nonblock");
	CHECK(accept(lfd, 0, 0) == -1 && errno == EAGAIN, 330, "accept eagain");
	CHECK(close(lfd) == 0, 331, "close listener");

	fd = socket(AF_INET, SOCK_STREAM, 0);
	CHECK(fd >= 3, 332, "client socket");
	memset(&in, 0, sizeof(in));
	in.sin_family = AF_INET;
	in.sin_addr.s_addr = inet_addr("10.0.2.2");
	in.sin_port = htons(8020);
	CHECK(connect(fd, (struct sockaddr *)&in, sizeof(in)) == 0, 333,
	      "connect host echo");
	CHECK(setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &rto, sizeof(rto)) == 0,
	      334, "client timeout");
	memset(&peer, 0, sizeof(peer));
	len = sizeof(peer);
	CHECK(getpeername(fd, (struct sockaddr *)&peer, &len) == 0 &&
	      peer.sin_addr.s_addr == inet_addr("10.0.2.2") &&
	      ntohs(peer.sin_port) == 8020, 335, "getpeername");
	{
		const char *req = "socket-ping";

		CHECK(send(fd, req, strlen(req), 0) == (ssize_t)strlen(req),
		      336, "send echo");
	}
	pfd.fd = fd;
	pfd.events = POLLIN;
	CHECK(poll(&pfd, 1, 5000) > 0 && (pfd.revents & POLLIN), 337,
	      "poll readable");
	{
		ssize_t n = recv(fd, buf, sizeof(buf) - 1, 0);

		CHECK(n == 11 && memcmp(buf, "socket-ping", 11) == 0, 338,
		      "recv echo");
	}
	CHECK(write(fd, "", 0) == 0, 340, "zero write");
	CHECK(shutdown(fd, SHUT_WR) == 0, 343, "shutdown wr");
	CHECK(send(fd, "x", 1, 0) == -1 && errno == EPIPE, 344,
	      "send after shutdown");
	CHECK(shutdown(fd, SHUT_RD) == 0 && recv(fd, buf, 1, 0) == 0, 345,
	      "shutdown rd");
	CHECK(shutdown(fd, 99) == -1 && errno == EINVAL, 346,
	      "shutdown bad how");
	CHECK(close(fd) == 0, 341, "close client");
	CHECK(getsockname(9999, (struct sockaddr *)&named, &len) == -1 &&
	      errno == EBADF, 342, "getsockname bad");
	puts("posix_probe: sockets ok");
}

void test_dir_path(void)
{
	DIR *dir;
	struct dirent *ent;
	char first[256];
	char resolved[64];
	char *alloc_path;
	struct dirent **list = 0;
	int found = 0;
	int n;

	dir = opendir(PROBE_DIR);
	CHECK(dir != 0, 350, "opendir");
	if (dir) {
		while ((ent = readdir(dir)) != 0) {
			if (strcmp(ent->d_name, "data.txt") == 0)
				found = 1;
		}
		CHECK(found, 351, "readdir data.txt");
		rewinddir(dir);
		ent = readdir(dir);
		CHECK(ent != 0, 352, "readdir after rewind");
		if (ent) {
			strcpy(first, ent->d_name);
			rewinddir(dir);
			ent = readdir(dir);
			CHECK(ent && strcmp(ent->d_name, first) == 0, 353,
			      "rewind repeat");
		}
		CHECK(closedir(dir) == 0, 354, "closedir");
	}
	CHECK(opendir(FILE_DIR) == 0 && errno == ENOTDIR, 355,
	      "opendir file");
	n = scandir(PROBE_DIR, &list, 0, alphasort);
	CHECK(n >= 1, 356, "scandir");
	if (n >= 1) {
		int sorted = 1;

		for (int i = 1; i < n; i++) {
			if (strcmp(list[i - 1]->d_name, list[i]->d_name) > 0)
				sorted = 0;
		}
		CHECK(sorted, 357, "scandir sorted");
		for (int i = 0; i < n; i++)
			free(list[i]);
		free(list);
	}
	CHECK(access(FILE_DIR, F_OK) == 0, 358, "access F_OK");
	CHECK(access(PROBE_DIR, R_OK | X_OK) == 0, 359, "access dir RW");
	CHECK(access(FILE_DIR, X_OK) == -1 && errno == EACCES, 360,
	      "access no x");
	CHECK(access("/no-such-entry", F_OK) == -1 && errno == ENOENT, 361,
	      "access missing");
	CHECK(realpath(FILE_DIR, resolved) == resolved &&
	      strcmp(resolved, FILE_DIR) == 0, 362, "realpath abs");
	CHECK(realpath("/iron/work/posix/../posix/data.txt", resolved) == resolved &&
	      strcmp(resolved, FILE_DIR) == 0, 363, "realpath dotdot");
	alloc_path = realpath(PROBE_DIR, 0);
	CHECK(alloc_path != 0 && strcmp(alloc_path, PROBE_DIR) == 0, 364,
	      "realpath alloc");
	free(alloc_path);
	CHECK(realpath("/no-such-entry", resolved) == 0 && errno == ENOENT,
	      365, "realpath missing");
	CHECK(chown("/no-such-entry", 1, 1) == -1 && errno == ENOENT, 366,
	      "chown missing");
	put_text("posix_probe: dirs ok\n");
}

void test_memory(void)
{
	char *p;
	int *arr;
	int i;
	void *aligned = 0;

	p = mmap(0, 8192, PROT_READ | PROT_WRITE,
		 MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	CHECK(p != MAP_FAILED, 60, "mmap");
	p[0] = 'a';
	p[8191] = 'b';
	CHECK(p[0] == 'a' && p[8191] == 'b', 61, "mmap touch");
	CHECK(mprotect(p, 4096, PROT_READ) == 0, 62, "mprotect ro");
	CHECK(mprotect(p, 4096, PROT_READ | PROT_WRITE) == 0,
	      63, "mprotect rw");
	CHECK(munmap(p, 8192) == 0, 64, "munmap");

	arr = calloc(16, sizeof(int));
	CHECK(arr != 0, 65, "calloc");
	for (i = 0; i < 16; i++)
		CHECK(arr[i] == 0, 66, "calloc zero");
	for (i = 0; i < 16; i++)
		arr[i] = i + 1;
	arr = realloc(arr, 32 * sizeof(int));
	CHECK(arr != 0, 67, "realloc");
	for (i = 0; i < 16; i++)
		CHECK(arr[i] == i + 1, 68, "realloc data");
	free(arr);
	CHECK(posix_memalign(&aligned, 64, 256) == 0, 69, "memalign");
	CHECK(((uintptr_t)aligned & 63) == 0, 70, "memalign aligned");
	memset(aligned, 'x', 256);
	free(aligned);
	put_text("posix_probe: memory ok\n");
}

void test_time(void)
{
	struct timespec rt, m0, m1;
	struct timespec req = { 0, 30000000L };
	time_t now;

	CHECK(clock_gettime(CLOCK_REALTIME, &rt) == 0, 72, "clock rt");
	CHECK(rt.tv_sec > 1700000000, 73, "clock rt sane");
	CHECK(clock_gettime(CLOCK_MONOTONIC, &m0) == 0, 74, "clock mono");
	CHECK(nanosleep(&req, 0) == 0, 75, "nanosleep");
	CHECK(clock_gettime(CLOCK_MONOTONIC, &m1) == 0, 76, "clock mono 2");
	CHECK(m1.tv_sec > m0.tv_sec ||
	      (m1.tv_sec == m0.tv_sec && m1.tv_nsec - m0.tv_nsec >= 10000000),
	      77, "nanosleep elapsed");
	now = time(0);
	CHECK(now > 1700000000, 78, "time");
	CHECK(sched_yield() == 0, 79, "sched_yield");
	put_text("posix_probe: time ok\n");
}
