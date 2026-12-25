/* SPDX-License-Identifier: GPL-2.0 */
#include <ironos/start.h>
#include <ironos/native.h>

#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <sched.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/utsname.h>
#include <time.h>
#include <unistd.h>

#define DIR "/iron/work/posix"
#define FILE_DIR DIR "/data.txt"
#define SUB_DIR DIR "/sub"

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
	CHECK(open(DIR "/missing", O_RDONLY) == -1, 13, "open missing");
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
	CHECK(close(p[0]) == 0 && close(p[1]) == 0, 44, "pipe close");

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
	put_text("posix_probe: threads ok\n");
}

__attribute__((noreturn)) void _start(struct ironos_start *start)
{
	(void)start;
	if (mkdir(DIR, 0755) != 0 && errno != EEXIST)
		fail(1, "mkdir probe dir");
	test_uname_errno();
	test_files();
	test_pipe_dirs();
	test_memory();
	test_time();
	test_threads();
	put_text("posix_probe: PASS\n");
	ironos_exit_code(0);
}
