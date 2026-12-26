/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_PROC_H
#define _IRONOS_PROC_H

#include <kernel/types.h>

/* Virtual layout shared by user images, libraries, and the user stack. */
#define USER_CODE_BASE  0x0000008000000000ULL
#define USER_MODULE_SPAN 0x01000000ULL
#define USER_MODULE_MAX 8
#define USER_STACK_BASE (USER_CODE_BASE + USER_MODULE_SPAN * USER_MODULE_MAX)
#define USER_STACK_PAGES 256
#define USER_STACK_TOP  (USER_STACK_BASE + USER_STACK_PAGES * 0x1000ULL)
#define USER_HEAP_BASE  USER_STACK_TOP
#define USER_HEAP_PAGES 65536
#define USER_HEAP_END   (USER_HEAP_BASE + USER_HEAP_PAGES * 0x1000ULL)
#define USER_MMAP_BASE  USER_HEAP_END
#define USER_MMAP_PAGES 1048576
#define USER_REGION_END (USER_MMAP_BASE + USER_MMAP_PAGES * 0x1000ULL)

struct task;
struct task_stdio;
struct user_vma_table;

struct user_vma_table *user_vma_create(void);
void user_vma_destroy(struct user_vma_table *table);
u64 user_vma_alloc(struct user_vma_table *table, u64 base, u64 limit,
		   u64 length, u32 flags);
int user_vma_place(struct user_vma_table *table, u64 start, u64 end,
		   u32 flags);
int user_vma_lookup(struct user_vma_table *table, u64 page, u32 *flags);
void user_vma_remove(struct user_vma_table *table, u64 start, u64 end);
int user_vma_protect(struct user_vma_table *table, u64 start, u64 end,
		     u32 flags);
u32 user_vma_count(struct user_vma_table *table);
int user_vma_get(struct user_vma_table *table, u32 index, u64 *start, u64 *end,
		 u32 *flags);
int user_image_proc_maps(struct task *task, char *buf, size_t size);
ssize_t user_image_exec_path(struct task *task, char *buf, size_t size);
u32 user_image_resident_pages(struct task *task);

int user_spawn(void);
int user_exec(const char *path, int argc, char **argv);
int user_exec_waited(const char *path, int argc, char **argv,
		     u32 parent_pid);
int user_exec_stdio(const char *path, int argc, char **argv,
		    u32 parent_pid, const struct task_stdio *stdio);
u64 user_mem_alloc(u64 size);
u64 user_mem_map(u64 length, u32 prot);
u64 user_mem_map_phys(const u64 *phys, u32 page_count, u32 prot);
u64 user_mem_map_at(u64 addr, u64 length, u32 prot);
long user_mem_protect(u64 addr, u64 length, u32 prot);
long user_mem_unmap(u64 addr, u64 length);
long user_mem_advise(u64 addr, u64 length, int advice);
int user_vma_covered(struct user_vma_table *table, u64 start, u64 end);
long user_thread_create(u64 entry, u64 stack, u64 arg, u64 fs_base);
int user_handle_page_fault(u64 addr);
int shm_open(u32 key, u32 pages);
u64 shm_map(int id, u32 prot);

#endif /* _IRONOS_PROC_H */
