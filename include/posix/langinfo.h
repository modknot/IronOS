/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _POSIX_LANGINFO_H
#define _POSIX_LANGINFO_H

#ifdef __cplusplus
extern "C" {
#endif

#include <locale.h>

#define CODESET 14
#define D_T_FMT 16
#define D_FMT 17
#define T_FMT 18
#define AM_STR 19
#define PM_STR 20

char *nl_langinfo(int item);

#ifdef __cplusplus
}
#endif

#endif
