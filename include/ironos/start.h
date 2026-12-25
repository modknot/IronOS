/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_START_H
#define _IRONOS_START_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>

#define IRONOS_START_MAGIC "IRONSTAR"
#define IRONOS_START_VERSION 2

/*
 * Handed to an IronOS program in RDI when it starts. The strings pointed to
 * by execfn and argv live on the program's initial stack above this header.
 * pid is not in the block; call ironos_getpid().
 */
/* Set by the runtime from the startup header before main runs. */
extern uint64_t ironos_program_base;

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
	uint64_t base;		/* ELF load bias of the main image */
	char *execfn;
	char *argv[];
};

#ifdef __cplusplus
}
#endif

#endif /* _IRONOS_START_H */