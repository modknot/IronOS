/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _POSIX_SETJMP_H
#define _POSIX_SETJMP_H

typedef long jmp_buf[8];
typedef jmp_buf sigjmp_buf;

int setjmp(jmp_buf env);
int _setjmp(jmp_buf env);
void longjmp(jmp_buf env, int val) __attribute__((noreturn));
void _longjmp(jmp_buf env, int val) __attribute__((noreturn));
void siglongjmp(sigjmp_buf env, int val) __attribute__((noreturn));
#define sigsetjmp(env, savemask) setjmp(env)

#endif
