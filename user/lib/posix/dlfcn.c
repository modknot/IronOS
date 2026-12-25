/* SPDX-License-Identifier: GPL-2.0 */
#include <dlfcn.h>

#include "dl-internal.h"

void *dlopen(const char *filename, int flags)
{
	dl_error_clear();
	return dl_core_open(filename, flags);
}

void *dlsym(void *handle, const char *symbol)
{
	dl_error_clear();
	return dl_core_sym(handle, symbol);
}

int dlclose(void *handle)
{
	dl_error_clear();
	return dl_core_close(handle);
}

char *dlerror(void)
{
	return (char *)dl_error_take();
}
