/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _POSIX_STDLIB_H
#define _POSIX_STDLIB_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stddef.h>

#define MB_CUR_MAX 4

void *malloc(size_t size);
void *calloc(size_t count, size_t size);
void *realloc(void *ptr, size_t size);
void free(void *ptr);
int posix_memalign(void **out, size_t alignment, size_t size);
void *aligned_alloc(size_t alignment, size_t size);
void abort(void) __attribute__((noreturn));
void exit(int status) __attribute__((noreturn));

typedef struct { int quot; int rem; } div_t;
typedef struct { long quot; long rem; } ldiv_t;
typedef struct { long long quot; long long rem; } lldiv_t;

int abs(int value);
long labs(long value);
long long llabs(long long value);
div_t div(int num, int den);
ldiv_t ldiv(long num, long den);
lldiv_t lldiv(long long num, long long den);
int atoi(const char *text);
long atol(const char *text);
long long atoll(const char *text);
long strtol(const char *text, char **end, int base);
unsigned long strtoul(const char *text, char **end, int base);
long long strtoll(const char *text, char **end, int base);
unsigned long long strtoull(const char *text, char **end, int base);
#include <locale.h>
long strtol_l(const char *text, char **end, int base, locale_t loc);
unsigned long strtoul_l(const char *text, char **end, int base, locale_t loc);
long long strtoll_l(const char *text, char **end, int base, locale_t loc);
unsigned long long strtoull_l(const char *text, char **end, int base, locale_t loc);
double strtod_l(const char *text, char **end, locale_t loc);
float strtof_l(const char *text, char **end, locale_t loc);
long double strtold_l(const char *text, char **end, locale_t loc);

double strtod(const char *text, char **end);
float strtof(const char *text, char **end);
long double strtold(const char *text, char **end);
int mbtowc(wchar_t *pwc, const char *s, size_t n);
int wctomb(char *s, wchar_t wc);
int mblen(const char *s, size_t n);
void qsort(void *base, size_t count, size_t size,
	   int (*compare)(const void *, const void *));
void *bsearch(const void *key, const void *base, size_t count, size_t size,
	      int (*compare)(const void *, const void *));
char *getenv(const char *name);
int setenv(const char *name, const char *value, int overwrite);
int unsetenv(const char *name);
extern char **environ;
int rand(void);
void srand(unsigned int seed);
#define RAND_MAX 2147483647
void *reallocarray(void *ptr, size_t nmemb, size_t size);

#ifdef __cplusplus
}
#endif

#endif
