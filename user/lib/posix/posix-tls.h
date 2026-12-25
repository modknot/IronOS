/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _POSIX_TLS_H
#define _POSIX_TLS_H

#include <stddef.h>
#include <stdint.h>

#define POSIX_TLS_RESERVE (64UL * 1024)

int posix_tls_register_main(void);
int posix_tls_add_module(const void *image, size_t filesz, size_t memsz,
			 size_t align, uint32_t *modid, uint32_t *offset);
void posix_tls_remove_module(uint32_t modid);
void posix_tls_init_module(void *tp, uint32_t modid);
void posix_tls_init_thread(void *tp);

#endif
