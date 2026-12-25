/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _POSIX_SETJMP_H
#define _POSIX_SETJMP_H

#ifdef __cplusplus
extern "C" {
#endif

#include <signal.h>

typedef long jmp_buf[8];
typedef struct {
	jmp_buf __env;
	sigset_t __mask;
	int __saved;
} sigjmp_buf;

int setjmp(jmp_buf env);
int _setjmp(jmp_buf env);
void longjmp(jmp_buf env, int val) __attribute__((noreturn));
void _longjmp(jmp_buf env, int val) __attribute__((noreturn));
void siglongjmp(sigjmp_buf env, int val) __attribute__((noreturn));
int __sigsetjmp(sigjmp_buf *env, int savemask);
#define sigsetjmp(env, savemask) __sigsetjmp(&(env), (savemask))

#ifdef __cplusplus
}
#endif

#endif
