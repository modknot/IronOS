/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _POSIX_REGEX_H
#define _POSIX_REGEX_H

#ifdef __cplusplus
extern "C" {
#endif

#include <sys/types.h>

typedef int regoff_t;

typedef struct {
	regoff_t rm_so;
	regoff_t rm_eo;
} regmatch_t;

typedef struct re_pattern_buffer {
	size_t re_nsub;
	void *re_ast;
	int re_flags;
	int re_error;
	char re_errmsg[64];
} regex_t;

#define REG_EXTENDED 1
#define REG_ICASE 2
#define REG_NOSUB 4
#define REG_NEWLINE 8

#define REG_NOTBOL 1
#define REG_NOTEOL 2
#define REG_STARTEND 4

#define REG_NOMATCH 1
#define REG_BADPAT 2
#define REG_ECOLLATE 3
#define REG_ECTYPE 4
#define REG_EESCAPE 5
#define REG_ESUBREG 6
#define REG_EBRACK 7
#define REG_EPAREN 8
#define REG_EBRACE 9
#define REG_BADBR 10
#define REG_ERANGE 11
#define REG_ESPACE 12
#define REG_BADRPT 13

int regcomp(regex_t *preg, const char *regex, int cflags);
int regexec(const regex_t *preg, const char *string, size_t nmatch,
	    regmatch_t pmatch[], int eflags);
void regfree(regex_t *preg);
size_t regerror(int errcode, const regex_t *preg, char *errbuf,
		size_t errbuf_size);

#ifdef __cplusplus
}
#endif

#endif
