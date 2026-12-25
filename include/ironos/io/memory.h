/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_IO_MEMORY_H
#define _IRONOS_IO_MEMORY_H

#ifdef __cplusplus
extern "C" {
#endif

#include <ironos/io/types.h>

#define IO_PAGE_SIZE 4096UL
#define IO_PAGE_SHIFT 12

void *io_mem_alloc(size_t size);
void *io_mem_zalloc(size_t size);
void *io_mem_realloc(void *ptr, size_t size);
void io_mem_free(const void *ptr);
u64 io_pages_alloc(u32 count);
void io_pages_free(u64 addr, u32 count);
u64 io_memory_total(void);
u64 io_memory_free(void);
u64 io_pages_total(void);
u64 io_pages_free_count(void);
int io_vmm_selftest(void);
void io_slab_print_stats(void);
unsigned long io_critical_enter(void);
void io_critical_leave(unsigned long flags);

#define IO_MAP_READ 1
#define IO_MAP_WRITE 2
#define IO_MAP_EXEC 4
#define IO_MAP_ANON 1
#define IO_MAP_PRIVATE 2
#define IO_MAP_FIXED 4

void *io_mmap(void *addr, size_t length, int prot, int flags);
void *io_mmap_file(long handle, size_t length, int prot);
long io_msync_file(long handle, const void *addr, size_t length,
		   size_t offset);
long io_mprotect(void *addr, size_t length, int prot);
long io_munmap(void *addr, size_t length);
long io_futex(void *addr, int op, unsigned int value,
	      unsigned long timeout_ms);
long io_set_fs_base(void *base);
void *io_get_fs_base(void);
long io_shm_open(unsigned int key, size_t pages);
void *io_shm_map(long id, int prot);

#ifdef __cplusplus
}
#endif

#endif /* _IRONOS_IO_MEMORY_H */
