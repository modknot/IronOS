/* SPDX-License-Identifier: GPL-2.0 */
#include <asm/io.h>
#include <kernel/errno.h>
#include <kernel/fs.h>
#include <kernel/mm.h>
#include <kernel/printk.h>
#include <kernel/proc.h>
#include <kernel/sched.h>
#include <kernel/security.h>
#include <kernel/string.h>
#include <kernel/vmm.h>

#include "elf-internal.h"

u64 user_mem_alloc(u64 size)
{
	struct task *task = task_current();
	struct exec_image *image;
	u64 start;
	u64 end;
	u64 page;

	if (!task || task->release != exec_image_release)
		return (u64)-ENOSYS;
	image = task->user_data;
	if (!image)
		return (u64)-ENOSYS;

	if (!image->heap_end)
		image->heap_end = USER_HEAP_BASE;
	start = (image->heap_end + 15) & ~15ULL;
	if (start < image->heap_end || start > USER_HEAP_END ||
	    size > USER_HEAP_END - start)
		return (u64)-ENOMEM;
	end = start + size;
	for (page = start & PAGE_MASK; page < end; page += PAGE_SIZE) {
		if (rust_vmm_translate(image->space, page))
			continue;
		if (image_map_page(image, page, 0) < 0)
			return (u64)-ENOMEM;
	}
	image->heap_end = end;
	return start;
}

static u32 user_prot_flags(u32 prot)
{
	u32 flags = 0;

	if (!(prot & 7))
		flags |= VMM_NOACCESS;
	if (prot & 2)
		flags |= VMM_WRITE;
	if (prot & 4)
		flags |= VMM_EXEC;
	return flags;
}

static void image_unmap_owned(struct exec_image *image, u64 page)
{
	int idx = image_page_index(image, page);

	if (idx < 0)
		return;
	rust_vmm_unmap(image->space, page);
	free_pages(image->pages[idx].phys, 1);
	image->pages[idx] = image->pages[--image->page_count];
}

u64 user_mem_map(u64 length, u32 prot)
{
	struct task *task = task_current();
	struct exec_image *image;
	u64 start;
	u32 flags;

	if (!task || task->release != exec_image_release)
		return (u64)-ENOSYS;
	image = task->user_data;
	if (!image)
		return (u64)-ENOSYS;
	if (prot & ~(u32)7)
		return (u64)-EINVAL;
	if (!length || length > (u64)USER_MMAP_PAGES * PAGE_SIZE)
		return (u64)-EINVAL;
	flags = user_prot_flags(prot) | VMM_USER;
	start = user_vma_alloc(image->vmas, USER_MMAP_BASE, USER_REGION_END,
			       length, flags);
	return start ? start : (u64)-ENOMEM;
}

u64 user_mem_map_at(u64 addr, u64 length, u32 prot)
{
	struct task *task = task_current();
	struct exec_image *image;
	u64 end;
	u32 flags;

	if (!task || task->release != exec_image_release)
		return (u64)-ENOSYS;
	image = task->user_data;
	if (!image)
		return (u64)-ENOSYS;
	if ((prot & ~(u32)7) || !length || (addr & (PAGE_SIZE - 1)) ||
	    addr < USER_MMAP_BASE || addr >= USER_REGION_END)
		return (u64)-EINVAL;
	if (length > USER_REGION_END - addr)
		return (u64)-ENOMEM;
	end = (addr + length + PAGE_SIZE - 1) & PAGE_MASK;
	if (end < addr || end > USER_REGION_END)
		return (u64)-ENOMEM;
	if (user_mem_unmap(addr, end - addr) < 0)
		return (u64)-EINVAL;
	flags = user_prot_flags(prot) | VMM_USER;
	if (user_vma_place(image->vmas, addr, end, flags) < 0)
		return (u64)-ENOMEM;
	return addr;
}

long user_mem_protect(u64 addr, u64 length, u32 prot)
{
	struct task *task = task_current();
	struct exec_image *image;
	u64 end;
	u64 page;
	u32 flags;

	if (!task || task->release != exec_image_release)
		return -ENOSYS;
	image = task->user_data;
	if (!image)
		return -ENOSYS;
	if ((prot & ~(u32)7) || !length || (addr & (PAGE_SIZE - 1)))
		return -EINVAL;
	if (addr < USER_CODE_BASE || addr >= USER_REGION_END ||
	    length > USER_REGION_END - addr)
		return -ENOMEM;
	end = (addr + length + PAGE_SIZE - 1) & PAGE_MASK;
	if (end < addr || end > USER_REGION_END)
		return -ENOMEM;
	flags = user_prot_flags(prot) | VMM_USER;
	if (user_vma_protect(image->vmas, addr, end, flags) == 0) {
		u32 index;

		for (index = 0; index < image->page_count; index++) {
			u64 virt = image->pages[index].virt;

			if (virt < addr || virt >= end)
				continue;
			if (rust_vmm_protect(image->space, virt, flags) < 0)
				return -ENOMEM;
		}
		return 0;
	}
	for (page = addr; page < end; page += PAGE_SIZE) {
		if (!rust_vmm_translate(image->space, page))
			return -ENOMEM;
		if (rust_vmm_protect(image->space, page, flags) < 0)
			return -ENOMEM;
	}
	return 0;
}

long user_mem_advise(u64 addr, u64 length, int advice)
{
	struct task *task = task_current();
	struct exec_image *image;
	u64 end;
	u64 page;

	if (!task || task->release != exec_image_release)
		return -ENOSYS;
	image = task->user_data;
	if (!image)
		return -ENOSYS;
	if (!length || (addr & (PAGE_SIZE - 1)) || advice < 0 || advice > 4)
		return -EINVAL;
	if (addr < USER_CODE_BASE || addr >= USER_REGION_END ||
	    length > USER_REGION_END - addr)
		return -EINVAL;
	end = (addr + length + PAGE_SIZE - 1) & PAGE_MASK;
	if (end < addr || end > USER_REGION_END)
		return -EINVAL;
	if (!user_vma_covered(image->vmas, addr, end))
		return -ENOMEM;
	if (advice != 4)
		return 0;
	for (page = addr; page < end; page += PAGE_SIZE) {
		u32 flags;

		if (image_page_index(image, page) < 0)
			continue;
		if (!user_vma_lookup(image->vmas, page, &flags) ||
		    !(flags & VMM_WRITE))
			continue;
		image_unmap_owned(image, page);
	}
	return 0;
}

u32 user_image_resident_pages(struct task *task)
{
	struct exec_image *image;

	if (!task || task->release != exec_image_release)
		return 0;
	image = task->user_data;
	return image ? image->page_count : 0;
}

ssize_t user_image_exec_path(struct task *task, char *buf, size_t size)
{
	struct exec_image *image;
	size_t len;

	if (!task || task->release != exec_image_release || !task->user_data)
		return -ENOENT;
	image = task->user_data;
	if (!buf || !size)
		return -EINVAL;
	len = strlen(image->path);
	if (len > size)
		len = size;
	memcpy(buf, image->path, len);
	return (ssize_t)len;
}

int user_image_proc_maps(struct task *task, char *buf, size_t size)
{
	struct exec_image *image;
	size_t off = 0;
	u32 count;
	u32 i;

	if (!task || task->release != exec_image_release || !task->user_data)
		return -ENOENT;
	if (!buf || !size)
		return 0;
	image = task->user_data;
	{
		u64 heap_end = image->heap_end;

		if (heap_end < USER_HEAP_BASE)
			heap_end = USER_HEAP_BASE;
		if (heap_end > USER_HEAP_END)
			heap_end = USER_HEAP_END;
		{
			int n = snprintf(buf, size,
					 "%llx-%llx rw-p 00000000 00:00 0 [stack]\n"
					 "%llx-%llx r-xp 00000000 00:00 0 %s\n",
					 (unsigned long long)USER_STACK_BASE,
					 (unsigned long long)USER_STACK_TOP,
					 (unsigned long long)USER_CODE_BASE,
					 (unsigned long long)(USER_CODE_BASE + USER_MODULE_SPAN),
					 task->name[0] ? task->name : "[code]");

			if (n > 0) {
				off = (size_t)n;
				if (off >= size) {
					buf[size - 1] = '\0';
					return (int)(size - 1);
				}
			}
			if (heap_end > USER_HEAP_BASE) {
				n = snprintf(buf + off, size - off,
					     "%llx-%llx rw-p 00000000 00:00 0 [heap]\n",
					     (unsigned long long)USER_HEAP_BASE,
					     (unsigned long long)heap_end);
				if (n > 0) {
					off += (size_t)n;
					if (off >= size) {
						buf[size - 1] = '\0';
						return (int)(size - 1);
					}
				}
			}
		}
	}
	count = user_vma_count(image->vmas);
	for (i = 0; i < count; i++) {
		u64 start, end;
		u32 flags;
		const char *label = "[anon]";
		char perms[5];
		int n;

		if (user_vma_get(image->vmas, i, &start, &end, &flags) < 0)
			continue;
		if (start >= USER_STACK_BASE && end <= USER_STACK_TOP)
			label = "[stack]";
		else if (start >= USER_HEAP_BASE && end <= USER_HEAP_END)
			label = "[heap]";
		else if (start >= USER_CODE_BASE && end <= USER_STACK_BASE)
			label = task->name[0] ? task->name : "[code]";
		perms[0] = (flags & VMM_NOACCESS) ? '-' : 'r';
		perms[1] = (flags & VMM_WRITE) ? 'w' : '-';
		perms[2] = (flags & VMM_EXEC) ? 'x' : '-';
		perms[3] = (flags & VMM_USER) ? 'p' : '-';
		perms[4] = '\0';
		n = snprintf(buf + off, off < size ? size - off : 0,
			     "%llx-%llx %s 00000000 00:00 0 %s\n",
			     (unsigned long long)start,
			     (unsigned long long)end, perms, label);
		if (n < 0)
			break;
		off += (size_t)n;
		if (off >= size) {
			off = size - 1;
			break;
		}
	}
	buf[off < size ? off : size - 1] = '\0';
	return (int)off;
}

long user_mem_unmap(u64 addr, u64 length)
{
	struct task *task = task_current();
	struct exec_image *image;
	u64 end;
	u64 page;

	if (!task || task->release != exec_image_release)
		return -ENOSYS;
	image = task->user_data;
	if (!image)
		return -ENOSYS;
	if (!length || (addr & (PAGE_SIZE - 1)))
		return -EINVAL;
	if (addr < USER_CODE_BASE || addr >= USER_REGION_END ||
	    length > USER_REGION_END - addr)
		return -EINVAL;
	end = (addr + length + PAGE_SIZE - 1) & PAGE_MASK;
	if (end < addr || end > USER_REGION_END)
		return -EINVAL;
	user_vma_remove(image->vmas, addr, end);
	for (page = addr; page < end; page += PAGE_SIZE) {
		if (image_page_index(image, page) >= 0) {
			image_unmap_owned(image, page);
		} else if (rust_vmm_translate(image->space, page)) {
			rust_vmm_unmap(image->space, page);
		}
	}
	return 0;
}

long user_thread_create(u64 entry, u64 stack, u64 arg, u64 fs_base)
{
	struct task *task = task_current();
	struct exec_image *image;
	struct task *thread;

	if (!task || task->release != exec_image_release)
		return -ENOSYS;
	image = task->user_data;
	if (!image)
		return -ENOSYS;
	if (entry < USER_CODE_BASE || entry >= USER_REGION_END ||
	    stack <= USER_CODE_BASE || stack > USER_REGION_END ||
	    (stack & 7))
		return -EINVAL;
	if (fs_base && (fs_base < USER_CODE_BASE || fs_base >= USER_REGION_END))
		return -EINVAL;

	image->refs++;
	thread = task_create_thread(entry, stack, arg, fs_base, image,
				    exec_image_release);
	if (!thread) {
		image->refs--;
		return -EAGAIN;
	}
	return (long)thread->pid;
}

u64 user_mem_map_phys(const u64 *phys, u32 page_count, u32 prot)
{
	struct task *task = task_current();
	struct exec_image *image;
	u64 start;
	u64 end;
	u32 flags = 0;
	u32 i;

	if (!task || task->release != exec_image_release)
		return (u64)-ENOSYS;
	image = task->user_data;
	if (!image || !phys || !page_count)
		return (u64)-EINVAL;
	if (page_count > USER_HEAP_PAGES)
		return (u64)-E2BIG;
	if (prot & ~(u32)7)
		return (u64)-EINVAL;

	if (!image->heap_end)
		image->heap_end = USER_HEAP_BASE;
	start = (image->heap_end + PAGE_SIZE - 1) & PAGE_MASK;
	end = start + (u64)page_count * PAGE_SIZE;
	if (end < start || end > USER_HEAP_END)
		return (u64)-ENOMEM;

	if (prot & 2)
		flags |= VMM_WRITE;
	if (prot & 4)
		flags |= VMM_EXEC;
	for (i = 0; i < page_count; i++) {
		u64 virt = start + (u64)i * PAGE_SIZE;

		if (!phys[i])
			return (u64)-EINVAL;
		if (rust_vmm_map(image->space, virt, phys[i],
				 flags | VMM_USER) < 0) {
			while (i > 0) {
				i--;
				rust_vmm_unmap(image->space,
					       start + (u64)i * PAGE_SIZE);
			}
			return (u64)-ENOMEM;
		}
	}
	image->heap_end = end;
	return start;
}
