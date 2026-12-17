/* SPDX-License-Identifier: GPL-2.0 */

#include <asm/desc.h>
#include <kernel/mm.h>
#include <kernel/printk.h>
#include <kernel/proc.h>
#include <kernel/sched.h>
#include <kernel/string.h>
#include <kernel/types.h>
#include <kernel/vmm.h>

#define IDENTITY_LIMIT 0x40000000ULL	/* 1 GiB, covers the loaded kernel */

extern u8 user_program_start[];
extern u8 user_program_end[];
unsigned long irq_save_flags(void);
void irq_restore_flags(unsigned long flags);

static void destroy_user(u64 space, u64 code_phys, u64 stack_phys)
{
	if (space)
		rust_vmm_destroy(space);
	if (code_phys)
		free_pages(code_phys, 1);
	if (stack_phys)
		free_pages(stack_phys, 1);
}

static void user_task_release(struct task *t)
{
	destroy_user(t->cr3, t->user_code_phys, t->user_stack_phys);
}

int user_spawn(void)
{
	u64 space;
	u64 code_phys;
	u64 stack_phys;
	u64 image_size;
	u64 addr;
	struct task *t;

	space = rust_vmm_create();
	if (!space) {
		printk("user: cannot create address space\n");
		return -1;
	}

	for (addr = 0; addr < IDENTITY_LIMIT; addr += 0x200000ULL) {
		if (rust_vmm_map_2m(space, addr, addr,
				    VMM_WRITE | VMM_EXEC) != 0) {
			printk("user: identity map failed at 0x%llx\n",
			       (unsigned long long)addr);
			destroy_user(space, 0, 0);
			return -1;
		}
	}

	code_phys = alloc_pages(1);
	stack_phys = alloc_pages(1);
	if (!code_phys || !stack_phys) {
		printk("user: out of memory for the image\n");
		destroy_user(space, code_phys, stack_phys);
		return -1;
	}

	image_size = (u64)(uintptr_t)user_program_end -
		     (u64)(uintptr_t)user_program_start;
	if (image_size > PAGE_SIZE) {
		printk("user: image too large (%llu bytes)\n",
		       (unsigned long long)image_size);
		destroy_user(space, code_phys, stack_phys);
		return -1;
	}

	{
		struct task *t;

		for (t = task_first(); t; t = task_next(t)) {
			if ((t->flags & TASK_FLAG_USER) &&
			    (t->user_code_phys == code_phys ||
			     t->user_stack_phys == stack_phys)) {
				printk("user: duplicate physical page %llx with pid %u\n",
				       (unsigned long long)code_phys, t->pid);
				destroy_user(space, code_phys, stack_phys);
				return -1;
			}
		}
	}

	memset((void *)(uintptr_t)code_phys, 0, PAGE_SIZE);
	memcpy((void *)(uintptr_t)code_phys, user_program_start, (size_t)image_size);
	memset((void *)(uintptr_t)stack_phys, 0, PAGE_SIZE);

	if (rust_vmm_map(space, USER_CODE_BASE, code_phys,
			 VMM_WRITE | VMM_USER | VMM_EXEC) != 0 ||
	    rust_vmm_map(space, USER_STACK_BASE, stack_phys,
			 VMM_WRITE | VMM_USER) != 0) {
		printk("user: cannot map the user image\n");
		destroy_user(space, code_phys, stack_phys);
		return -1;
	}

	unsigned long flags;
	int pid;

	/*
	 * task_link() makes the task runnable; a timer tick here could run
	 * it to completion and task_reap() would free the struct before
	 * this function reads its pid. Keep IRQs off across the read.
	 */
	flags = irq_save_flags();
	t = task_create_user(space, USER_CODE_BASE, USER_STACK_TOP, 0,
			     code_phys, stack_phys, NULL,
			     NULL,
			     user_task_release, "user",
				     TASK_PARENT_NONE);
	if (!t) {
		irq_restore_flags(flags);
		destroy_user(space, code_phys, stack_phys);
		return -1;
	}
	pid = (int)t->pid;
	irq_restore_flags(flags);

	printk("user: spawned pid %u (%llu byte image)\n",
	       pid, (unsigned long long)image_size);
	return pid;
}
