/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_START_H
#define _IRONOS_START_H

#include <stdint.h>

#define IRONOS_START_MAGIC "IRONSTAR"
#define IRONOS_START_VERSION 1

/*
 * Handed to an IronOS program in RDI when it starts. The strings pointed to
 * by execfn and argv live on the program's initial stack above this header.
 * pid is not in the block; call ironos_getpid().
 */
struct ironos_start {
	char magic[8];
	uint32_t version;
	uint32_t size;
	uint32_t uid;
	uint32_t gid;
	uint32_t page_size;
	uint32_t argc;
	uint32_t heap_pages;
	uint32_t reserved;
	char *execfn;
	char *argv[];
};

#endif /* _IRONOS_START_H */