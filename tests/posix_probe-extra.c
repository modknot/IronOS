/* SPDX-License-Identifier: GPL-2.0 */
#include "posix_probe.h"

void test_unix_path(void)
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

void test_affinity_set(void)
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

void test_symlink_path(void)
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

void test_wait(void)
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
