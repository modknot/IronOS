/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _DL_INTERNAL_H
#define _DL_INTERNAL_H

#include <stdint.h>
#include <stddef.h>

void dl_error_clear(void);
void dl_error_set(const char *fmt, ...);
const char *dl_error_take(void);

void *dl_core_open(const char *name, int flags);
void *dl_core_sym(void *handle, const char *name);
int dl_core_close(void *handle);

#endif
