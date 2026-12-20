/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_MM_H
#define _IRONOS_MM_H
#include <kernel/types.h>
#define PAGE_SIZE 4096UL
#define PAGE_SHIFT 12
#define PAGE_MASK (~(PAGE_SIZE - 1))
void *kmalloc(size_t size);
void *kzalloc(size_t size);
void *krealloc(void *ptr, size_t size);
void *rust_kzalloc(size_t size);
void rust_kfree(const void *ptr);
void kfree(const void *ptr);
u64 alloc_pages(u32 count);
void free_pages(u64 addr, u32 count);
u64 total_memory_bytes(void);
u64 free_memory_bytes(void);
u64 total_pages_count(void);
u64 free_pages_count(void);
int rust_vmm_selftest(void);
void slab_print_stats(void);
#endif
