/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_PROC_H
#define _IRONOS_PROC_H

#include <kernel/types.h>

/* Virtual layout shared by user images, libraries, and the user stack. */
#define USER_CODE_BASE  0x0000008000000000ULL
#define USER_MODULE_SPAN 0x01000000ULL
#define USER_MODULE_MAX 8
#define USER_STACK_BASE (USER_CODE_BASE + USER_MODULE_SPAN * USER_MODULE_MAX)
#define USER_STACK_PAGES 16
#define USER_STACK_TOP  (USER_STACK_BASE + USER_STACK_PAGES * 0x1000ULL)
#define USER_HEAP_BASE  USER_STACK_TOP
#define USER_HEAP_PAGES 16384
#define USER_HEAP_END   (USER_HEAP_BASE + USER_HEAP_PAGES * 0x1000ULL)
#define USER_REGION_END (USER_HEAP_END)

struct task_stdio;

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
long user_thread_create(u64 entry, u64 stack, u64 arg, u64 fs_base);
int user_handle_page_fault(u64 addr);
int shm_open(u32 key, u32 pages);
u64 shm_map(int id, u32 prot);

#endif /* _IRONOS_PROC_H */
