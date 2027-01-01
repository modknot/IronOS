/* SPDX-License-Identifier: GPL-2.0 */
#include "posix_probe.h"

static int int_cmp(const void *a, const void *b)
{
	int x = *(const int *)a;
	int y = *(const int *)b;

	return (x > y) - (x < y);
}

void test_stdlib_ext(void)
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

void test_printf_stdio(void)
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

volatile int sig1_hits;
volatile int sig2_hits;
volatile int siginfo_hits;
volatile int siginfo_signo;
volatile uintptr_t siginfo_sp;
volatile uintptr_t siginfo_uc;
volatile uintptr_t siginfo_alt_base;
volatile uintptr_t siginfo_alt_size;

void on_sig1(int sig)
{
	if (sig == SIGUSR1)
		sig1_hits++;
}

void on_sig2(int sig)
{
	if (sig == SIGUSR2)
		sig2_hits++;
}

void on_siginfo(int sig, void *info, void *uc)
{
	volatile char here;

	siginfo_signo = sig;
	siginfo_sp = (uintptr_t)&here;
	siginfo_uc = (uintptr_t)uc;
	(void)info;
	siginfo_hits++;
}

void test_float_printf(void)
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

ucontext_t uc_main;
ucontext_t uc_child;
volatile int uc_arg_value;

void uc_child_entry(int a, int b)
{
	uc_arg_value = a * 100 + b;
}

void test_termios_passwd_getopt(void)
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
	CHECK(pw && strcmp(pw->pw_name, "overlord") == 0 &&
	      strcmp(pw->pw_shell, "/bin/sh") == 0 &&
	      getpwnam("overlord") == pw, 526, "getpwuid overlord");
	CHECK(getpwnam("no-such-user") == 0, 527, "getpwnam missing");
	CHECK(getpwuid_r(getuid(), &(struct passwd){0}, buf, sizeof(buf),
			 &pw) == 0 && pw && pw->pw_uid == getuid(), 528,
	      "getpwuid_r");
	gr = getgrgid(0);
	CHECK(gr && strcmp(gr->gr_name, "overlord") == 0 &&
	      getgrnam("overlord") == gr, 529, "getgrgid overlord");
	{
		gid_t groups[4];
		int ng = 4;

		CHECK(getgrouplist("overlord", 0, groups, &ng) == 1 &&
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

void test_setjmp_glob(void)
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
