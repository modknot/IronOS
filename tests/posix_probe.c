/* SPDX-License-Identifier: GPL-2.0 */
#include <ironos/start.h>
#include <ironos/native.h>

#include <arpa/inet.h>
#include <dirent.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <langinfo.h>
#include <locale.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <pthread.h>
#include <sched.h>
#include <semaphore.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/auxv.h>
#include <sys/epoll.h>
#include <sys/eventfd.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <sys/statfs.h>
#include <sys/statvfs.h>
#include <sys/file.h>
#include <ucontext.h>
#include <math.h>
#include <termios.h>
#include <sys/ioctl.h>
#include <pwd.h>
#include <grp.h>
#include <getopt.h>
#include <setjmp.h>
#include <fnmatch.h>
#include <glob.h>
#include <regex.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/timerfd.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/utsname.h>
#include <sys/wait.h>
#include <sys/uio.h>
#include <time.h>
#include <unistd.h>
#include <wchar.h>
#include <wctype.h>
#include <uchar.h>

#define PROBE_DIR "/iron/work/posix"
#define FILE_DIR PROBE_DIR "/data.txt"
#define SUB_DIR PROBE_DIR "/sub"

static size_t text_len(const char *text)
{
	size_t n = 0;

	while (text[n])
		n++;
	return n;
}

static void put_text(const char *text)
{
	(void)ironos_write(text, text_len(text));
}

static void put_long(long value)
{
	char buf[24];
	int n = 0;
	unsigned long v = value < 0 ? (unsigned long)(-value) : (unsigned long)value;

	if (value < 0)
		put_text("-");
	if (!v) {
		put_text("0");
		return;
	}
	while (v && n < (int)sizeof(buf)) {
		buf[n++] = (char)('0' + v % 10);
		v /= 10;
	}
	while (n--)
		(void)ironos_write(&buf[n], 1);
}

static void fail(int code, const char *where)
{
	put_text("posix_probe: FAIL ");
	put_text(where);
	put_text("\n");
	ironos_exit_code(code);
}

#define CHECK(cond, code, where) do { if (!(cond)) fail(code, where); } while (0)

static void test_uname_errno(void)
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

static void test_files(void)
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

static void test_pipe_dirs(void)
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

static void test_sockets(void)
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

static void test_dir_path(void)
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

static void test_memory(void)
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

static void test_time(void)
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

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cond = PTHREAD_COND_INITIALIZER;
static pthread_once_t once = PTHREAD_ONCE_INIT;
static pthread_key_t key;
static pthread_key_t dtor_key;
static int counter;
static int once_count;
static int cond_flag;
static int cond_seen;
static int dtor_count;
static int thread_key_ok = 1;

struct worker_arg {
	int rounds;
	void *keyval;
};

static void once_init(void)
{
	once_count++;
}

static void key_dtor(void *value)
{
	if (value)
		dtor_count++;
}

static void *worker(void *arg)
{
	struct worker_arg *w = arg;
	int i;

	errno = ENOENT;
	if (pthread_setspecific(key, w->keyval) != 0)
		thread_key_ok = 0;
	if (pthread_getspecific(key) != w->keyval)
		thread_key_ok = 0;
	if (pthread_setspecific(dtor_key, w) != 0)
		thread_key_ok = 0;
	pthread_once(&once, once_init);
	for (i = 0; i < w->rounds; i++) {
		if (pthread_mutex_lock(&lock) != 0)
			thread_key_ok = 0;
		counter++;
		if (pthread_mutex_unlock(&lock) != 0)
			thread_key_ok = 0;
	}
	return w->keyval;
}

static void *cond_waiter(void *arg)
{
	(void)arg;
	if (pthread_mutex_lock(&lock) != 0)
		return 0;
	while (!cond_flag)
		if (pthread_cond_wait(&cond, &lock) != 0)
			break;
	cond_seen = 1;
	(void)pthread_mutex_unlock(&lock);
	return (void *)0x777;
}

static void test_env_time_locale(void)
{
	time_t epoch = 0;
	time_t t;
	struct tm tmv;
	struct tm out;
	char buf[128];

	CHECK(setenv("IRONOS_TEST", "one", 1) == 0, 370, "setenv");
	CHECK(getenv("IRONOS_TEST") && strcmp(getenv("IRONOS_TEST"), "one") == 0,
	      371, "getenv");
	CHECK(setenv("IRONOS_TEST", "two", 0) == 0 &&
	      strcmp(getenv("IRONOS_TEST"), "one") == 0, 372, "setenv no overwrite");
	CHECK(setenv("IRONOS_TEST", "two", 1) == 0 &&
	      strcmp(getenv("IRONOS_TEST"), "two") == 0, 373, "setenv overwrite");
	CHECK(environ != 0, 374, "environ");
	CHECK(unsetenv("IRONOS_TEST") == 0 && getenv("IRONOS_TEST") == 0,
	      375, "unsetenv");
	CHECK(setenv("BAD=NAME", "x", 1) == -1 && errno == EINVAL, 376,
	      "setenv invalid");
	CHECK(setenv("", "x", 1) == -1 && errno == EINVAL, 377,
	      "setenv empty");

	CHECK(gmtime_r(&epoch, &tmv) == &tmv && tmv.tm_year == 70 &&
	      tmv.tm_mon == 0 && tmv.tm_mday == 1 && tmv.tm_wday == 4 &&
	      tmv.tm_yday == 0, 378, "gmtime epoch");
	CHECK(localtime_r(&epoch, &out) == &out && out.tm_hour == 0, 379,
	      "localtime");
	memset(&tmv, 0, sizeof(tmv));
	tmv.tm_year = 124;
	tmv.tm_mon = 1;
	tmv.tm_mday = 29;
	tmv.tm_hour = 12;
	tmv.tm_min = 34;
	tmv.tm_sec = 56;
	t = mktime(&tmv);
	CHECK(t > 0 && tmv.tm_year == 124 && tmv.tm_mon == 1 &&
	      tmv.tm_mday == 29 && tmv.tm_hour == 12 && tmv.tm_min == 34 &&
	      tmv.tm_sec == 56 && tmv.tm_yday == 59, 380, "mktime roundtrip");
	CHECK(gmtime_r(&t, &out) == &out && out.tm_wday == 4, 381,
	      "mktime weekday");
	CHECK(difftime(t, t + 5) == -5.0, 382, "difftime");
	CHECK(strftime(buf, sizeof(buf), "%F %T %a %b", &tmv) == 27 &&
	      strcmp(buf, "2024-02-29 12:34:56 Thu Feb") == 0, 383,
	      "strftime");
	CHECK(strftime(buf, sizeof(buf), "%Y-%j %Z %z", &tmv) == 18 &&
	      strcmp(buf, "2024-060 UTC +0000") == 0, 384, "strftime yday");
	CHECK(strftime(buf, sizeof(buf), "%Y-%m-%d", &tmv) == 10 &&
	      strcmp(buf, "2024-02-29") == 0, 385, "strftime date");
	CHECK(clock_getres(CLOCK_MONOTONIC, &(struct timespec){0}) == 0, 386,
	      "clock_getres");

	CHECK(strcmp(setlocale(LC_ALL, ""), "C") == 0, 387, "setlocale");
	CHECK(localeconv() != 0 && strcmp(localeconv()->decimal_point, ".") == 0,
	      388, "localeconv");
	CHECK(strcmp(nl_langinfo(CODESET), "UTF-8") == 0, 389, "nl_langinfo");
	printf("posix_probe: env time locale ok\n");
}

static void test_threads(void)
{
	pthread_t main_id = pthread_self();
	pthread_t t1, t2;
	struct worker_arg a1 = { 500, (void *)0x1234 };
	struct worker_arg a2 = { 500, (void *)0x5678 };
	void *r1 = 0, *r2 = 0;
	pthread_mutexattr_t mattr;
	pthread_mutex_t rlock;
	struct timespec req = { 0, 1000000L };

	CHECK(main_id != 0 && pthread_equal(main_id, pthread_self()), 80,
	      "self");
	CHECK(pthread_key_create(&key, 0) == 0, 81, "key create");
	CHECK(pthread_key_create(&dtor_key, key_dtor) == 0, 82,
	      "dtor key create");
	CHECK(pthread_setspecific(key, (void *)0xaa) == 0, 83, "main key");
	CHECK(pthread_getspecific(key) == (void *)0xaa, 84, "main key get");
	errno = EACCES;
	CHECK(pthread_create(&t1, 0, worker, &a1) == 0, 85, "create 1");
	CHECK(pthread_create(&t2, 0, worker, &a2) == 0, 86, "create 2");
	CHECK(pthread_join(t1, &r1) == 0, 87, "join 1");
	CHECK(pthread_join(t2, &r2) == 0, 88, "join 2");
	CHECK(r1 == (void *)0x1234 && r2 == (void *)0x5678, 89,
	      "join retval");
	CHECK(counter == 1000, 90, "mutex counter");
	CHECK(once_count == 1, 91, "once");
	CHECK(thread_key_ok, 92, "thread keys");
	CHECK(dtor_count == 2, 93, "key destructor");
	CHECK(pthread_getspecific(key) == (void *)0xaa, 94, "main key kept");
	CHECK(errno == EACCES, 95, "main errno isolated");

	CHECK(pthread_create(&t1, 0, cond_waiter, 0) == 0, 96,
	      "cond create");
	CHECK(pthread_mutex_lock(&lock) == 0, 97, "cond lock");
	cond_flag = 1;
	CHECK(pthread_cond_signal(&cond) == 0, 98, "cond signal");
	CHECK(pthread_mutex_unlock(&lock) == 0, 99, "cond unlock");
	CHECK(pthread_join(t1, &r1) == 0 && r1 == (void *)0x777,
	      100, "cond join");
	CHECK(cond_seen == 1, 101, "cond seen");

	CHECK(pthread_mutexattr_init(&mattr) == 0, 102, "attr init");
	CHECK(pthread_mutexattr_settype(&mattr, PTHREAD_MUTEX_RECURSIVE) == 0,
	      103, "attr recursive");
	CHECK(pthread_mutex_init(&rlock, &mattr) == 0, 104, "rmutex init");
	CHECK(pthread_mutex_lock(&rlock) == 0, 105, "rmutex lock 1");
	CHECK(pthread_mutex_lock(&rlock) == 0, 106, "rmutex lock 2");
	CHECK(pthread_mutex_unlock(&rlock) == 0, 107, "rmutex unlock 1");
	CHECK(pthread_mutex_unlock(&rlock) == 0, 108, "rmutex unlock 2");
	CHECK(pthread_mutex_destroy(&rlock) == 0, 109, "rmutex destroy");
	(void)req;
	{
		pthread_rwlock_t rw = PTHREAD_RWLOCK_INITIALIZER;
		sem_t sem;
		struct timespec past, now;
		int sv = 0;

		CHECK(pthread_rwlock_rdlock(&rw) == 0, 110, "rw rdlock 1");
		CHECK(pthread_rwlock_rdlock(&rw) == 0, 111, "rw rdlock 2");
		CHECK(pthread_rwlock_trywrlock(&rw) == EBUSY, 112,
		      "rw trywr busy");
		CHECK(pthread_rwlock_unlock(&rw) == 0, 113, "rw unlock 1");
		CHECK(pthread_rwlock_unlock(&rw) == 0, 131, "rw unlock 2");
		CHECK(pthread_rwlock_wrlock(&rw) == 0, 114, "rw wrlock");
		CHECK(pthread_rwlock_tryrdlock(&rw) == EBUSY, 115,
		      "rw tryrd busy");
		CHECK(pthread_rwlock_unlock(&rw) == 0, 116, "rw unlock w");
		CHECK(pthread_rwlock_destroy(&rw) == 0, 117, "rw destroy");

		CHECK(sem_init(&sem, 0, 1) == 0, 118, "sem init");
		CHECK(sem_wait(&sem) == 0, 119, "sem wait");
		CHECK(sem_trywait(&sem) == EAGAIN, 120, "sem trywait");
		CHECK(sem_post(&sem) == 0 && sem_post(&sem) == 0, 121,
		      "sem post");
		CHECK(sem_getvalue(&sem, &sv) == 0 && sv == 2, 122, "sem value");
		CHECK(clock_gettime(CLOCK_REALTIME, &now) == 0, 123, "now");
		past = now;
		past.tv_sec--;
		CHECK(sem_timedwait(&sem, &past) == 0, 124, "sem timedwait av");
		CHECK(sem_wait(&sem) == 0, 125, "sem wait 2");
		CHECK(sem_timedwait(&sem, &past) == ETIMEDOUT, 126,
		      "sem timedwait timeout");
		CHECK(sem_destroy(&sem) == 0, 127, "sem destroy");

		CHECK(pthread_mutex_lock(&lock) == 0, 128, "cw lock");
		CHECK(pthread_cond_timedwait(&cond, &lock, &past) == ETIMEDOUT,
		      129, "cond timedwait timeout");
		CHECK(pthread_mutex_unlock(&lock) == 0, 130, "cw unlock");
	}
	{
		pthread_mutex_t echeck;
		int mtype = -1, pshared = -1, robust = -1;
		pthread_spinlock_t spin = 0;
		pthread_barrier_t bar;
		pthread_condattr_t ca;
		pthread_cond_t mcond;
		pthread_attr_t tattr;
		size_t gsize = 0;
		int scope = -1, clock_id = -1;
		struct timespec mnow;

		CHECK(pthread_mutexattr_init(&mattr) == 0 &&
		      pthread_mutexattr_settype(&mattr, PTHREAD_MUTEX_ERRORCHECK) == 0 &&
		      pthread_mutexattr_gettype(&mattr, &mtype) == 0 &&
		      mtype == PTHREAD_MUTEX_ERRORCHECK, 160, "errorcheck attr");
		CHECK(pthread_mutexattr_setpshared(&mattr, PTHREAD_PROCESS_SHARED) == 0 &&
		      pthread_mutexattr_getpshared(&mattr, &pshared) == 0 &&
		      pshared == PTHREAD_PROCESS_SHARED, 161, "mutex pshared");
		CHECK(pthread_mutexattr_setrobust(&mattr, PTHREAD_MUTEX_ROBUST) == 0 &&
		      pthread_mutexattr_getrobust(&mattr, &robust) == 0 &&
		      robust == PTHREAD_MUTEX_ROBUST, 162, "mutex robust attr");
		CHECK(pthread_mutex_init(&echeck, &mattr) == 0, 163, "errorcheck init");
		CHECK(pthread_mutex_lock(&echeck) == 0 &&
		      pthread_mutex_lock(&echeck) == EDEADLK &&
		      pthread_mutex_consistent(&echeck) == 0, 164,
		      "errorcheck deadlock");
		CHECK(pthread_mutex_unlock(&echeck) == 0 &&
		      pthread_mutex_unlock(&echeck) == EPERM, 165,
		      "errorcheck unlock owner");
		(void)pthread_mutex_destroy(&echeck);

		CHECK(pthread_spin_init(&spin, 0) == 0 &&
		      pthread_spin_lock(&spin) == 0 &&
		      pthread_spin_trylock(&spin) == EBUSY &&
		      pthread_spin_unlock(&spin) == 0 &&
		      pthread_spin_destroy(&spin) == 0, 166, "spinlock");

		CHECK(pthread_barrier_init(&bar, 0, 1) == 0 &&
		      pthread_barrier_wait(&bar) == PTHREAD_BARRIER_SERIAL_THREAD &&
		      pthread_barrier_destroy(&bar) == 0, 167, "barrier serial");

		CHECK(pthread_condattr_init(&ca) == 0 &&
		      pthread_condattr_setclock(&ca, CLOCK_MONOTONIC) == 0 &&
		      pthread_condattr_getclock(&ca, &clock_id) == 0 &&
		      clock_id == CLOCK_MONOTONIC, 168, "condattr clock");
		CHECK(pthread_cond_init(&mcond, &ca) == 0, 169, "cond mono init");
		CHECK(pthread_mutex_lock(&lock) == 0 &&
		      clock_gettime(CLOCK_MONOTONIC, &mnow) == 0, 170,
		      "mono now");
		mnow.tv_sec--;
		CHECK(pthread_cond_timedwait(&mcond, &lock, &mnow) == ETIMEDOUT &&
		      pthread_mutex_unlock(&lock) == 0, 171,
		      "cond mono timeout");
		(void)pthread_condattr_destroy(&ca);
		(void)pthread_cond_destroy(&mcond);

		CHECK(pthread_attr_init(&tattr) == 0 &&
		      pthread_attr_setguardsize(&tattr, 4096) == 0 &&
		      pthread_attr_getguardsize(&tattr, &gsize) == 0 &&
		      gsize == 4096 && pthread_attr_getscope(&tattr, &scope) == 0,
		      172, "attr guardsize");
		(void)pthread_attr_destroy(&tattr);
	}
	put_text("posix_probe: threads ok\n");
}

static int int_cmp(const void *a, const void *b)
{
	int x = *(const int *)a;
	int y = *(const int *)b;

	return (x > y) - (x < y);
}

static void test_stdlib_ext(void)
{
	char *end = 0;
	char buf[64];
	char *text = buf;
	char *word;
	char *saved = 0;
	char *line = 0;
	size_t cap = 0;
	int values[] = { 9, 2, 7, 1, 5 };
	int key = 7;
	int *found;
	fpos_t pos;
	FILE *f;
	char *fmt = 0;

	CHECK(strtol("  -42xyz", &end, 10) == -42 && strcmp(end, "xyz") == 0,
	      132, "strtol basic");
	CHECK(strtol("0x1f", &end, 0) == 31 && *end == '\0', 133, "strtol hex");
	CHECK(strtol("777", 0, 8) == 511, 134, "strtol octal");
	errno = 0;
	CHECK(strtoul("-1", 0, 10) == (unsigned long)-1, 135, "strtoul neg");
	errno = 0;
	CHECK(strtoll("9223372036854775808", 0, 10) == 9223372036854775807LL &&
	      errno == ERANGE, 136, "strtoll overflow");
	errno = 0;
	CHECK(strtol("12", 0, 1) == 0 && errno == EINVAL, 137, "strtol bad base");
	CHECK(atoi(" 123") == 123 && atol("-9") == -9, 138, "atoi atol");
	CHECK(abs(-5) == 5 && labs(-7L) == 7L, 139, "abs");
	{
		div_t d = div(-7, 2);

		CHECK(d.quot == -3 && d.rem == -1, 140, "div");
	}

	qsort(values, 5, sizeof(values[0]), int_cmp);
	CHECK(values[0] == 1 && values[1] == 2 && values[2] == 5 &&
	      values[3] == 7 && values[4] == 9, 141, "qsort");
	found = bsearch(&key, values, 5, sizeof(values[0]), int_cmp);
	CHECK(found && *found == 7, 142, "bsearch");
	CHECK(bsearch(&key, values, 2, sizeof(values[0]), int_cmp) == 0,
	      143, "bsearch miss");

	strcpy(buf, "ab");
	CHECK(strcmp(strcat(buf, "cd"), "abcd") == 0, 144, "strcat");
	CHECK(strcmp(strncat(buf, "efgh", 2), "abcdef") == 0, 145, "strncat");
	CHECK(strnlen("hello", 3) == 3 && memchr("hello", 'l', 5) != 0,
	      146, "strnlen memchr");
	CHECK(strspn("abc123", "abc") == 3 && strcspn("abc123", "123") == 3,
	      147, "strspn cspn");
	CHECK(strpbrk("abc123", "23") != 0 && strcmp(strpbrk("abc123", "23"), "23") == 0,
	      148, "strpbrk");
	strcpy(text, "one two");
	word = strtok_r(text, " ,", &saved);
	CHECK(word && strcmp(word, "one") == 0, 149, "strtok 1");
	word = strtok_r(0, " ,", &saved);
	CHECK(word && strcmp(word, "two") == 0, 150, "strtok 2");
	CHECK(strcasecmp("AbC", "aBc") == 0 && strncasecmp("ABCx", "abcy", 3) == 0,
	      151, "strcasecmp");
	CHECK(strstr(strerror(ENOENT), "No such") != 0, 152, "strerror");
	{
		char *dup = strdup("dup me");

		CHECK(dup && strcmp(dup, "dup me") == 0, 153, "strdup");
		free(dup);
	}

	f = fopen(FILE_DIR, "w");
	CHECK(f != 0, 154, "stdio2 open w");
	CHECK(fputs("one\ntwo\nthree", f) >= 0, 155, "stdio2 fputs");
	CHECK(fclose(f) == 0, 156, "stdio2 close");
	f = fopen(FILE_DIR, "r");
	CHECK(f != 0, 157, "stdio2 open r");
	CHECK(getline(&line, &cap, f) == 4 && strcmp(line, "one\n") == 0,
	      158, "getline 1");
	CHECK(getline(&line, &cap, f) == 4 && strcmp(line, "two\n") == 0,
	      159, "getline 2");
	CHECK(fseeko(f, 0, SEEK_SET) == 0 && ftello(f) == 0, 160, "fseeko");
	setbuf(f, 0);
	CHECK(fgetpos(f, &pos) == 0 && pos == 0, 161, "fgetpos");
	CHECK(fsetpos(f, &pos) == 0, 162, "fsetpos");
	CHECK(fgetc(f) == 'o', 163, "fgetc after fsetpos");
	CHECK(fclose(f) == 0, 164, "stdio2 close r");
	free(line);
	CHECK(asprintf(&fmt, "v=%d %s", 42, "ok") == 7 &&
	      strcmp(fmt, "v=42 ok") == 0, 165, "asprintf");
	free(fmt);
	put_text("posix_probe: stdlib ok\n");
}

static void test_printf_stdio(void)
{
	char buf[128];
	FILE *f;
	char line[32];
	int n;

	n = snprintf(buf, sizeof(buf),
		     "v=%d h=%08x s=%-5s c=%c %%", 42, 0xabc, "hi", 'Z');
	if (!(n == 30 && strcmp(buf, "v=42 h=00000abc s=hi    c=Z %") == 0))
		printf("DBG n=%d buf=[%s]\n", n, buf);
	CHECK(n == 29 && strcmp(buf, "v=42 h=00000abc s=hi    c=Z %") == 0,
	      110, "snprintf basic");
	CHECK(snprintf(buf, sizeof(buf), "%+05d %.3d %#x %#o", 7, 7, 0x1f, 8) > 0 &&
	      strcmp(buf, "+0007 007 0x1f 010") == 0, 111, "snprintf flags");
	CHECK(snprintf(buf, sizeof(buf), "%lld %llu", -1234567890123LL,
		       18446744073709551615ULL) > 0 &&
	      strcmp(buf, "-1234567890123 18446744073709551615") == 0,
	      112, "snprintf long long");
	CHECK(snprintf(buf, sizeof(buf), "%*.*s|%p", 6, 2, "abcdef",
		       (void *)0x1234) > 0 &&
	      strcmp(buf, "    ab|0x1234") == 0, 113, "snprintf width p");
	CHECK(snprintf(buf, 4, "%s", "abcdef") == 6 && strcmp(buf, "abc") == 0,
	      114, "snprintf truncate");

	f = fopen(FILE_DIR, "w");
	CHECK(f != 0, 115, "fopen write");
	CHECK(fprintf(f, "line %d\n", 7) == 7, 116, "fprintf");
	CHECK(fclose(f) == 0, 117, "fclose write");
	f = fopen(FILE_DIR, "r");
	CHECK(f != 0, 118, "fopen read");
	CHECK(fgets(line, sizeof(line), f) && strcmp(line, "line 7\n") == 0,
	      119, "fgets");
	CHECK(feof(f) == 0, 120, "feof before");
	CHECK(fgetc(f) == EOF && feof(f), 121, "feof after");
	CHECK(fclose(f) == 0, 122, "fclose read");
	CHECK(puts("posix_probe: stdio ok") >= 0, 123, "puts");
	printf("posix_probe: printf ok\n");
}

static volatile int sig1_hits;
static volatile int sig2_hits;
static volatile int siginfo_hits;
static volatile int siginfo_signo;
static volatile uintptr_t siginfo_sp;
static volatile uintptr_t siginfo_uc;
static volatile uintptr_t siginfo_alt_base;
static volatile uintptr_t siginfo_alt_size;

static void on_sig1(int sig)
{
	if (sig == SIGUSR1)
		sig1_hits++;
}

static void on_sig2(int sig)
{
	if (sig == SIGUSR2)
		sig2_hits++;
}

static void on_siginfo(int sig, void *info, void *uc)
{
	volatile char here;

	siginfo_signo = sig;
	siginfo_sp = (uintptr_t)&here;
	siginfo_uc = (uintptr_t)uc;
	(void)info;
	siginfo_hits++;
}

static void test_float_printf(void)
{
	char buf[128];

	CHECK(snprintf(buf, sizeof(buf), "%.2f", 3.14159) == 4 &&
	      strcmp(buf, "3.14") == 0, 170, "printf f basic");
	CHECK(snprintf(buf, sizeof(buf), "%.0f", 2.5) == 1 &&
	      strcmp(buf, "2") == 0, 171, "printf f tie even down");
	CHECK(snprintf(buf, sizeof(buf), "%.0f", 3.5) == 1 &&
	      strcmp(buf, "4") == 0, 172, "printf f tie even up");
	CHECK(snprintf(buf, sizeof(buf), "%.2f", 0.125) == 4 &&
	      strcmp(buf, "0.12") == 0, 173, "printf f tie .125");
	CHECK(snprintf(buf, sizeof(buf), "%.2f", 0.375) == 4 &&
	      strcmp(buf, "0.38") == 0, 174, "printf f tie .375");
	CHECK(snprintf(buf, sizeof(buf), "%.2f", -0.004) == 5 &&
	      strcmp(buf, "-0.00") == 0, 175, "printf f neg zero");
	CHECK(snprintf(buf, sizeof(buf), "%e", 12345.678) == 12 &&
	      strcmp(buf, "1.234568e+04") == 0, 176, "printf e basic");
	CHECK(snprintf(buf, sizeof(buf), "%.2e", 0.001234) == 8 &&
	      strcmp(buf, "1.23e-03") == 0, 177, "printf e small");
	CHECK(snprintf(buf, sizeof(buf), "%E", 12345.678) == 12 &&
	      strcmp(buf, "1.234568E+04") == 0, 178, "printf E upper");
	CHECK(snprintf(buf, sizeof(buf), "%g", 123.0) == 3 &&
	      strcmp(buf, "123") == 0, 179, "printf g integer");
	CHECK(snprintf(buf, sizeof(buf), "%.3g", 999.9) == 5 &&
	      strcmp(buf, "1e+03") == 0, 180, "printf g carry exp");
	CHECK(snprintf(buf, sizeof(buf), "%g", 0.0001) == 6 &&
	      strcmp(buf, "0.0001") == 0, 181, "printf g fixed small");
	CHECK(snprintf(buf, sizeof(buf), "%g", 0.00001) == 5 &&
	      strcmp(buf, "1e-05") == 0, 182, "printf g scientific small");
	CHECK(snprintf(buf, sizeof(buf), "%.4g", 123.456) == 5 &&
	      strcmp(buf, "123.5") == 0, 183, "printf g round");
	CHECK(snprintf(buf, sizeof(buf), "%g", 1.0) == 1 &&
	      strcmp(buf, "1") == 0, 184, "printf g one");
	CHECK(snprintf(buf, sizeof(buf), "%8.2f", 3.5) == 8 &&
	      strcmp(buf, "    3.50") == 0, 185, "printf f width");
	CHECK(snprintf(buf, sizeof(buf), "%-8.2f", 3.5) == 8 &&
	      strcmp(buf, "3.50    ") == 0, 186, "printf f left");
	CHECK(snprintf(buf, sizeof(buf), "%08.2f", -3.5) == 8 &&
	      strcmp(buf, "-0003.50") == 0, 187, "printf f zero pad");
	CHECK(snprintf(buf, sizeof(buf), "%f", __builtin_inf()) == 3 &&
	      strcmp(buf, "inf") == 0, 188, "printf inf");
	CHECK(snprintf(buf, sizeof(buf), "%+F", __builtin_inf()) == 4 &&
	      strcmp(buf, "+INF") == 0, 189, "printf plus INF");
	CHECK(snprintf(buf, sizeof(buf), "%f", __builtin_nan("")) == 3 &&
	      strcmp(buf, "nan") == 0, 190, "printf nan");
	CHECK(snprintf(buf, sizeof(buf), "%a", 1.5) == 8 &&
	      strcmp(buf, "0x1.8p+0") == 0, 191, "printf a");
	CHECK(snprintf(buf, sizeof(buf), "%a", 0.5) == 6 &&
	      strcmp(buf, "0x1p-1") == 0, 192, "printf a frac exp");
	CHECK(snprintf(buf, sizeof(buf), "%.1Lf", (long double)2.5) == 3 &&
	      strcmp(buf, "2.5") == 0, 193, "printf long double");
	CHECK(snprintf(buf, sizeof(buf), "%#.0f", 3.0) == 2 &&
	      strcmp(buf, "3.") == 0, 194, "printf alt f");
	CHECK(snprintf(buf, sizeof(buf), "%#.4g", 12.0) == 5 &&
	      strcmp(buf, "12.00") == 0, 195, "printf alt g");
	CHECK(snprintf(buf, sizeof(buf), "%.2f", 9.999) == 5 &&
	      strcmp(buf, "10.00") == 0, 196, "printf f carry");
	CHECK(snprintf(buf, sizeof(buf), "%.2f", 1e20) == 24 &&
	      strcmp(buf, "100000000000000000000.00") == 0, 197,
	      "printf f huge");
	printf("posix_probe: float printf ok\n");
}

int posix_host_symbol(void)
{
	return 1234;
}

static ucontext_t uc_main;
static ucontext_t uc_child;
static volatile int uc_arg_value;

static void uc_child_entry(int a, int b)
{
	uc_arg_value = a * 100 + b;
}

static void test_termios_passwd_getopt(void)
{
	struct termios tio;
	struct winsize ws;
	struct passwd *pw;
	struct group *gr;
	char buf[128];
	char *argv[] = { (char *)"probe", (char *)"-a", (char *)"-o",
			 (char *)"val", (char *)"--long=xyz", (char *)"arg", 0 };
	int c, seen_a = 0, seen_o = 0, seen_l = 0;
	static const struct option longopts[] = {
		{ "long", required_argument, 0, 'L' },
		{ 0, 0, 0, 0 }
	};

	CHECK(isatty(0) == 1 && isatty(1) == 1, 520, "isatty console");
	CHECK(tcgetattr(1, &tio) == 0 && (tio.c_lflag & ECHO), 521,
	      "tcgetattr");
	cfmakeraw(&tio);
	CHECK(tcsetattr(1, TCSANOW, &tio) == 0 &&
	      tcgetattr(1, &tio) == 0 && !(tio.c_lflag & ECHO) &&
	      !(tio.c_oflag & OPOST), 522, "tcsetattr raw");
	CHECK(ioctl(1, TIOCGWINSZ, &ws) == 0 && ws.ws_col == 80 &&
	      ws.ws_row == 25, 523, "ioctl winsize");
	CHECK(strcmp(ttyname(1), "/dev/tty") == 0 && ttyname(99) == 0 &&
	      errno == EBADF, 524, "ttyname");
	CHECK(ioctl(9999, TCGETS, &tio) == -1 && errno == EBADF, 525,
	      "ioctl bad fd");

	pw = getpwuid(0);
	CHECK(pw && strcmp(pw->pw_name, "root") == 0 &&
	      strcmp(pw->pw_shell, "/bin/sh") == 0 &&
	      getpwnam("root") == pw, 526, "getpwuid root");
	CHECK(getpwnam("no-such-user") == 0, 527, "getpwnam missing");
	CHECK(getpwuid_r(getuid(), &(struct passwd){0}, buf, sizeof(buf),
			 &pw) == 0 && pw && pw->pw_uid == getuid(), 528,
	      "getpwuid_r");
	gr = getgrgid(0);
	CHECK(gr && strcmp(gr->gr_name, "root") == 0 &&
	      getgrnam("root") == gr, 529, "getgrgid root");
	{
		gid_t groups[4];
		int ng = 4;

		CHECK(getgrouplist("root", 0, groups, &ng) == 1 &&
		      ng == 1 && groups[0] == 0, 530, "getgrouplist");
	}

	optind = 1;
	opterr = 0;
	while ((c = getopt_long(7, argv, "ao:", longopts, 0)) != -1) {
		if (c == 'a')
			seen_a = 1;
		else if (c == 'o' && optarg && strcmp(optarg, "val") == 0)
			seen_o = 1;
		else if (c == 'L')
			seen_l = 1;
	}
	CHECK(seen_a && seen_o && seen_l && optind == 5 &&
	      strcmp(argv[optind], "arg") == 0, 531, "getopt_long");
	optind = 1;
	c = getopt(7, argv, "z");
	CHECK(c == -1 || c == 'a' || c == '?', 532, "getopt reset");
	printf("posix_probe: termios passwd getopt ok\n");
}

static volatile int jmp_marker;

static void test_setjmp_glob(void)
{
	jmp_buf jb;
	int r;
	glob_t g;
	int gfound = 0;

	jmp_marker = 0;
	r = setjmp(jb);
	if (r == 0) {
		jmp_marker = 1;
		longjmp(jb, 7);
	}
	CHECK(r == 7 && jmp_marker == 1, 533, "setjmp longjmp");
	CHECK(fnmatch("*.mexi", "posixprobe.mexi", 0) == 0 &&
	      fnmatch("a?c", "abc", 0) == 0 &&
	      fnmatch("[a-c]x", "bx", 0) == 0 &&
	      fnmatch("*", ".hidden", FNM_PERIOD) == 1, 534, "fnmatch");
	CHECK(fnmatch("a/*", "a/b/c", FNM_PATHNAME) == 1, 535,
	      "fnmatch pathname");
	memset(&g, 0, sizeof(g));
	r = glob("/iron/work/*probe*", 0, 0, &g);
	for (size_t i = 0; i < g.gl_pathc; i++)
		if (strstr(g.gl_pathv[i], "posixprobe"))
			gfound = 1;
	CHECK(r == 0 && g.gl_pathc >= 1 && gfound, 536, "glob abs");
	globfree(&g);
	memset(&g, 0, sizeof(g));
	r = glob("no_such_dir_xyz/*.foo", 0, 0, &g);
	CHECK(r == GLOB_NOMATCH && g.gl_pathc == 0, 537, "glob nomatch");
	globfree(&g);
	memset(&g, 0, sizeof(g));
	r = glob("no_such_dir_xyz/*.foo", GLOB_NOCHECK, 0, &g);
	CHECK(r == 0 && g.gl_pathc == 1 &&
	      strcmp(g.gl_pathv[0], "no_such_dir_xyz/*.foo") == 0, 538,
	      "glob nocheck");
	globfree(&g);
	printf("posix_probe: setjmp fnmatch glob ok\n");
}

static void test_regex(void)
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

static void test_statfs_locks(void)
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

static void test_math(void)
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

static void test_ucontext(void)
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

static void test_epoll_eventfd(void)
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

static void test_misc_compat(void)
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

static void test_dirfd_at(void)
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

static void test_timerfd(void)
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

static void test_clock_nanosleep(void)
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

static void test_tls_main(void)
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

static void test_udp_socket(void)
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

static void test_sigsetjmp(void)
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

static void test_wchar(void)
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

static void test_dlopen(void)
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

static void test_signals(void)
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

static void test_posix_spawn(void)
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

static void test_lock_query(void)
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

static void test_auxv_phdr(void)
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

static void test_madvise(void)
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

static void test_extra_compat(void)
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

static void test_unix_socketpair(void)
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

static void test_procfs(void)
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

static void test_proc_exe(void)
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

static void test_mmap_extra(void)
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

static void test_affinity(void)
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

static void test_unix_path(void)
{
	const char *path = "/tmp/ironos-unix.sock";
	const char *missing = "/tmp/ironos-missing.sock";
	struct sockaddr_un sa;
	struct sockaddr_un got;
	socklen_t sl;
	struct pollfd pfd;
	char buf[16];
	int lfd;
	int cfd;
	int sfd;
	int bfd;
	int xfd;

	lfd = socket(AF_UNIX, SOCK_STREAM, 0);
	CHECK(lfd >= 3, 765, "unix path socket");
	memset(&sa, 0, sizeof(sa));
	sa.sun_family = AF_UNIX;
	strcpy(sa.sun_path, path);
	CHECK(bind(lfd, (struct sockaddr *)&sa, sizeof(sa)) == 0, 766,
	      "unix path bind");
	CHECK(listen(lfd, 4) == 0, 767, "unix path listen");
	memset(&got, 0, sizeof(got));
	sl = sizeof(got);
	CHECK(getsockname(lfd, (struct sockaddr *)&got, &sl) == 0 &&
	      got.sun_family == AF_UNIX && strcmp(got.sun_path, path) == 0,
	      768, "unix path getsockname");
	pfd.fd = lfd;
	pfd.events = POLLIN;
	pfd.revents = 0;
	CHECK(poll(&pfd, 1, 0) == 0, 769, "unix listener poll empty");
	cfd = socket(AF_UNIX, SOCK_STREAM, 0);
	CHECK(cfd >= 3 && connect(cfd, (struct sockaddr *)&sa, sizeof(sa)) == 0,
	      770, "unix path connect");
	pfd.revents = 0;
	CHECK(poll(&pfd, 1, 1000) == 1 && (pfd.revents & POLLIN), 771,
	      "unix listener poll pending");
	sfd = accept(lfd, NULL, NULL);
	CHECK(sfd >= 3 && sfd != lfd && sfd != cfd, 772, "unix path accept");
	CHECK(send(cfd, "near", 4, 0) == 4, 773, "unix path client send");
	memset(buf, 0, sizeof(buf));
	CHECK(recv(sfd, buf, sizeof(buf), 0) == 4 &&
	      memcmp(buf, "near", 4) == 0, 774, "unix path server recv");
	CHECK(send(sfd, "far", 3, 0) == 3, 775, "unix path server send");
	memset(buf, 0, sizeof(buf));
	CHECK(recv(cfd, buf, sizeof(buf), 0) == 3 &&
	      memcmp(buf, "far", 3) == 0, 776, "unix path client recv");
	CHECK(fcntl(lfd, F_SETFL, O_NONBLOCK) == 0, 777,
	      "unix listener nonblock");
	CHECK(accept(lfd, NULL, NULL) == -1 && errno == EAGAIN, 778,
	      "unix accept eagain");
	bfd = socket(AF_UNIX, SOCK_STREAM, 0);
	CHECK(bfd >= 3 && bind(bfd, (struct sockaddr *)&sa, sizeof(sa)) == 0 &&
	      listen(bfd, 1) == -1 && errno == EADDRINUSE, 779,
	      "unix duplicate listen");
	close(bfd);
	memset(&sa, 0, sizeof(sa));
	sa.sun_family = AF_UNIX;
	strcpy(sa.sun_path, missing);
	xfd = socket(AF_UNIX, SOCK_STREAM, 0);
	CHECK(xfd >= 3 && connect(xfd, (struct sockaddr *)&sa, sizeof(sa)) == -1 &&
	      errno == ENOENT, 780, "unix missing path");
	close(xfd);
	CHECK(shutdown(cfd, SHUT_WR) == 0, 781, "unix path shutdown wr");
	CHECK(recv(sfd, buf, sizeof(buf), 0) == 0, 782, "unix path peer eof");
	CHECK(close(sfd) == 0 && close(cfd) == 0 && close(lfd) == 0, 783,
	      "unix path close");
	lfd = socket(AF_UNIX, SOCK_STREAM, 0);
	memset(&sa, 0, sizeof(sa));
	sa.sun_family = AF_UNIX;
	strcpy(sa.sun_path, path);
	CHECK(lfd >= 3 && bind(lfd, (struct sockaddr *)&sa, sizeof(sa)) == 0 &&
	      listen(lfd, 1) == 0, 784, "unix path relisten");
	close(lfd);
	printf("posix_probe: unix path socket ok\n");
}

static void test_affinity_set(void)
{
	cpu_set_t set;
	long cpus = sysconf(_SC_NPROCESSORS_ONLN);
	int cpu;

	CPU_ZERO(&set);
	CPU_SET(0, &set);
	CHECK(sched_setaffinity(0, sizeof(set), &set) == 0, 785,
	      "setaffinity cpu0");
	CPU_ZERO(&set);
	CHECK(sched_getaffinity(0, sizeof(set), &set) == 0, 786,
	      "getaffinity narrowed");
	CHECK(CPU_ISSET(0, &set) && !CPU_ISSET(1, &set), 787,
	      "affinity mask narrowed");
	CPU_ZERO(&set);
	CHECK(sched_setaffinity(0, sizeof(set), &set) == -1 &&
	      errno == EINVAL, 788, "setaffinity empty mask");
	CHECK(sched_setaffinity(0, sizeof(set), NULL) == -1 &&
	      errno == EINVAL, 789, "setaffinity null mask");
	CHECK(sched_getaffinity(0, sizeof(set), NULL) == -1 &&
	      errno == EINVAL, 790, "getaffinity null mask");
	CPU_ZERO(&set);
	for (cpu = 0; cpu < cpus && cpu < 64; cpu++)
		CPU_SET(cpu, &set);
	CHECK(sched_setaffinity(0, sizeof(set), &set) == 0, 791,
	      "setaffinity restore");
	CPU_ZERO(&set);
	CHECK(sched_getaffinity(0, sizeof(set), &set) == 0 &&
	      CPU_ISSET(0, &set), 792, "getaffinity restored");
	printf("posix_probe: affinity set ok\n");
}

static void test_symlink_path(void)
{
	char buf[64];
	struct stat st;
	char target[64];
	int fd;
	ssize_t n;

	CHECK(symlink("data.txt", PROBE_DIR "/link-rel") == 0, 793,
	      "symlink relative");
	memset(&st, 0, sizeof(st));
	CHECK(lstat(PROBE_DIR "/link-rel", &st) == 0 && S_ISLNK(st.st_mode),
	      794, "lstat symlink");
	CHECK(stat(PROBE_DIR "/link-rel", &st) == 0 && S_ISREG(st.st_mode),
	      795, "stat follows symlink");
	memset(buf, 0, sizeof(buf));
	n = readlink(PROBE_DIR "/link-rel", buf, sizeof(buf) - 1);
	CHECK(n == 8 && !memcmp(buf, "data.txt", 8), 796, "readlink symlink");
	CHECK(symlink(PROBE_DIR "/link-rel", PROBE_DIR "/link-rel") == -1 &&
	      errno == EEXIST, 797, "symlink eexist");
	CHECK(symlink("", PROBE_DIR "/link-empty") == -1 && errno == EINVAL,
	      798, "symlink empty target");
	strcpy(target, "/no/such/target");
	CHECK(symlink(target, PROBE_DIR "/link-dangling") == 0, 799,
	      "symlink dangling");
	CHECK(stat(PROBE_DIR "/link-dangling", &st) == -1 && errno == ENOENT,
	      800, "dangling stat fails");
	memset(&st, 0, sizeof(st));
	CHECK(lstat(PROBE_DIR "/link-dangling", &st) == 0 &&
	      S_ISLNK(st.st_mode), 801, "dangling lstat works");
	/* /iron is ext2; exercise the on-disk symlink path as well. */
	unlink(PROBE_DIR "/sym-target");
	fd = open(PROBE_DIR "/sym-target", O_WRONLY | O_CREAT | O_TRUNC, 0644);
	CHECK(fd >= 0 && write(fd, "symdata", 7) == 7 && close(fd) == 0, 802,
	      "symlink target create");
	CHECK(symlink("sym-target", PROBE_DIR "/sym-link") == 0, 803,
	      "ext2 symlink");
	memset(buf, 0, sizeof(buf));
	n = readlink(PROBE_DIR "/sym-link", buf, sizeof(buf) - 1);
	CHECK(n == 10 && !memcmp(buf, "sym-target", 10), 804,
	      "ext2 readlink");
	fd = open(PROBE_DIR "/sym-link", O_RDONLY);
	memset(buf, 0, sizeof(buf));
	n = fd >= 0 ? read(fd, buf, sizeof(buf)) : -1;
	if (fd >= 0)
		close(fd);
	CHECK(n == 7 && !memcmp(buf, "symdata", 7), 805, "ext2 symlink open");
	CHECK(stat(PROBE_DIR "/sym-link", &st) == 0 && st.st_size == 7, 806,
	      "ext2 symlink stat target");
	CHECK(lstat(PROBE_DIR "/sym-link", &st) == 0 && S_ISLNK(st.st_mode),
	      807, "ext2 symlink lstat");
	CHECK(unlink(PROBE_DIR "/sym-link") == 0 &&
	      unlink(PROBE_DIR "/sym-target") == 0, 808, "ext2 symlink unlink");
	CHECK(unlink(PROBE_DIR "/link-rel") == 0 &&
	      unlink(PROBE_DIR "/link-dangling") == 0, 809,
	      "symlink cleanup");
	printf("posix_probe: symlink ok\n");
}

static void test_wait(void)
{
	char *argv[3];
	unsigned int pid;
	int status = 0;
	pid_t r;

	argv[0] = (char *)"posixprobe";
	argv[1] = (char *)"child";
	argv[2] = 0;
	pid = (unsigned int)ironos_spawn("/iron/work/posixprobe.mexi", argv);
	CHECK((long)pid > 0, 150, "spawn child");
	r = waitpid((pid_t)pid, &status, 0);
	CHECK(r == (pid_t)pid, 151, "waitpid");
	CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 42, 152,
	      "wait status");
	puts("posix_probe: wait ok");
}

__attribute__((noreturn)) void _start(struct ironos_start *start)
{
	ironos_program_base = start ? start->base : 0;
	if (start->argc > 1 && strcmp(start->argv[1], "child") == 0)
		ironos_exit_code(42);
	if (start->argc > 1 && strcmp(start->argv[1], "lockchild") == 0) {
		struct flock lk;
		int lfd = open(FILE_DIR, O_RDWR | O_CREAT, 0644);

		if (lfd < 0)
			ironos_exit_code(1);
		memset(&lk, 0, sizeof(lk));
		lk.l_type = F_WRLCK;
		lk.l_whence = SEEK_SET;
		if (fcntl(lfd, F_SETLK, &lk) != 0)
			ironos_exit_code(2);
		{
			struct timespec ts = { 1, 200000000 };

			nanosleep(&ts, 0);
		}
		ironos_exit_code(43);
	}
	if (mkdir(PROBE_DIR, 0755) != 0 && errno != EEXIST)
		fail(1, "mkdir probe dir");
	test_uname_errno();
	test_files();
	test_pipe_dirs();
	test_sockets();
	test_dir_path();
	test_memory();
	test_time();
	test_env_time_locale();
	test_threads();
	test_stdlib_ext();
	test_printf_stdio();
	test_float_printf();
	test_misc_compat();
	test_epoll_eventfd();
	test_ucontext();
	test_math();
	test_statfs_locks();
	test_termios_passwd_getopt();
	test_setjmp_glob();
	test_regex();
	test_wchar();
	test_sigsetjmp();
	test_udp_socket();
	test_dirfd_at();
	test_tls_main();
	test_clock_nanosleep();
	test_timerfd();
	test_dlopen();
	test_signals();
	test_wait();
	test_posix_spawn();
	test_lock_query();
	test_auxv_phdr();
	test_madvise();
	test_extra_compat();
	test_unix_socketpair();
	test_procfs();
	test_proc_exe();
	test_mmap_extra();
	test_affinity();
	test_unix_path();
	test_affinity_set();
	test_symlink_path();
	put_text("posix_probe: PASS\n");
	ironos_exit_code(0);
}
