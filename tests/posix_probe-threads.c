/* SPDX-License-Identifier: GPL-2.0 */
#include "posix_probe.h"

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

void test_env_time_locale(void)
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

void test_threads(void)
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
