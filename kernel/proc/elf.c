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

static int file_read_full(struct inode *inode, void *buf, u64 len, u64 pos);

void exec_image_release(struct task *task)
{
	struct exec_image *image = task->user_data;
	u32 i;

	if (!image)
		return;
	if (image->refs > 1) {
		image->refs--;
		return;
	}
	if (image->space)
		rust_vmm_destroy(image->space);
	user_vma_destroy(image->vmas);
	for (i = 0; i < image->page_count; i++)
		free_pages(image->pages[i].phys, 1);
	kfree(image->pages);
	kfree(image);
}

int image_page_index(const struct exec_image *image, u64 virt)
{
	u64 page = virt & PAGE_MASK;
	u32 i;

	for (i = 0; i < image->page_count; i++) {
		if (image->pages[i].virt == page)
			return (int)i;
	}
	return -1;
}

static int image_track_page(struct exec_image *image, u64 virt, u64 phys)
{
	struct image_page *pages;
	u32 cap;

	if (image->page_count == image->page_cap) {
		cap = image->page_cap ? image->page_cap * 2 : ELF_PAGE_INIT;
		if (cap <= image->page_cap || cap > ELF_PAGE_MAX)
			return -ENOMEM;
		pages = krealloc(image->pages, sizeof(*pages) * cap);
		if (!pages)
			return -ENOMEM;
		image->pages = pages;
		image->page_cap = cap;
	}
	image->pages[image->page_count].virt = virt;
	image->pages[image->page_count].phys = phys;
	image->page_count++;
	return 0;
}

int image_map_page(struct exec_image *image, u64 virt, u32 flags)
{
	u64 page = virt & PAGE_MASK;
	u64 phys;

	if (image_page_index(image, page) >= 0)
		return 0;

	phys = alloc_pages(1);
	if (!phys)
		return -ENOMEM;
	memset((void *)(uintptr_t)phys, 0, PAGE_SIZE);
	if (rust_vmm_map(image->space, page, phys,
			 flags | VMM_USER | VMM_WRITE) < 0) {
		free_pages(phys, 1);
		return -ENOMEM;
	}
	if (image_track_page(image, page, phys) < 0) {
		rust_vmm_unmap(image->space, page);
		free_pages(phys, 1);
		return -ENOMEM;
	}
	return 0;
}

static int image_fault_page(struct exec_image *image, u64 virt)
{
	u64 page = virt & PAGE_MASK;
	u64 phys;
	u32 i;

	if (rust_vmm_translate(image->space, page))
		return 0;
	for (i = 0; i < image->lazy_count; i++) {
		struct exec_lazy *seg = &image->lazy[i];
		u64 rel;
		u64 chunk;

		if (page < seg->start || page >= seg->end)
			continue;
		phys = alloc_pages(1);
		if (!phys)
			return -ENOMEM;
		memset((void *)(uintptr_t)phys, 0, PAGE_SIZE);
		rel = page - seg->start;
		chunk = 0;
		if (rel < seg->filesz) {
			chunk = seg->filesz - rel;
			if (chunk > PAGE_SIZE)
				chunk = PAGE_SIZE;
			if (file_read_full(seg->inode, (void *)(uintptr_t)phys,
					   chunk, seg->file_offset + rel) < 0) {
				free_pages(phys, 1);
				return -EIO;
			}
		}
		if (rust_vmm_map(image->space, page, phys, seg->flags) < 0) {
			free_pages(phys, 1);
			return -ENOMEM;
		}
		if (image_track_page(image, page, phys) < 0) {
			rust_vmm_unmap(image->space, page);
			free_pages(phys, 1);
			return -ENOMEM;
		}
		return 0;
	}
	{
		u32 flags;

		if (!user_vma_lookup(image->vmas, page, &flags))
			return -EFAULT;
		if (flags & VMM_NOACCESS)
			return -EFAULT;
		phys = alloc_pages(1);
		if (!phys)
			return -ENOMEM;
		memset((void *)(uintptr_t)phys, 0, PAGE_SIZE);
		if (rust_vmm_map(image->space, page, phys, flags) < 0) {
			free_pages(phys, 1);
			return -ENOMEM;
		}
		if (image_track_page(image, page, phys) < 0) {
			rust_vmm_unmap(image->space, page);
			free_pages(phys, 1);
			return -ENOMEM;
		}
		return 0;
	}
}

int user_handle_page_fault(u64 addr)
{
	struct task *task = task_current();
	struct exec_image *image;

	if (!task || task->release != exec_image_release)
		return -1;
	image = task->user_data;
	if (!image || image_fault_page(image, addr) < 0)
		return -1;
	{
		u64 old = read_cr3();

		if (old != image->space)
			write_cr3(image->space);
		rust_vmm_invlpg(addr & PAGE_MASK);
		if (old != image->space)
			write_cr3(old);
	}
	return 0;
}

int image_copy_to(struct exec_image *image, u64 virt,
			 const void *src, u64 len)
{
	const u8 *input = src;

	while (len) {
		u64 phys = rust_vmm_translate(image->space, virt);
		u64 offset = virt & (PAGE_SIZE - 1);
		u64 count = PAGE_SIZE - offset;

		if (!phys)
			return -EFAULT;
		if (count > len)
			count = len;
		memcpy((void *)(uintptr_t)phys, input, (size_t)count);
		input += count;
		virt += count;
		len -= count;
	}
	return 0;
}

int image_copy_from(struct exec_image *image, void *dst,
			   u64 virt, u64 len)
{
	u8 *output = dst;

	while (len) {
		u64 phys = rust_vmm_translate(image->space, virt);
		u64 offset = virt & (PAGE_SIZE - 1);
		u64 count = PAGE_SIZE - offset;

		if (!phys && image_fault_page(image, virt) == 0)
			phys = rust_vmm_translate(image->space, virt);
		if (!phys)
			return -EFAULT;
		if (count > len)
			count = len;
		memcpy(output, (const void *)(uintptr_t)phys,
		       (size_t)count);
		output += count;
		virt += count;
		len -= count;
	}
	return 0;
}

int image_read_u32(struct exec_image *image, u64 virt, u32 *out)
{
	return image_copy_from(image, out, virt, sizeof(*out));
}

static int image_string(struct exec_image *image, u64 virt,
			char *out, size_t size)
{
	size_t i;

	if (!size)
		return -EINVAL;
	for (i = 0; i < size; i++) {
		if (image_copy_from(image, out + i, virt + i, 1) < 0)
			return -EFAULT;
		if (!out[i])
			return 0;
	}
	out[size - 1] = '\0';
	return -ENAMETOOLONG;
}

int object_string(struct exec_image *image,
			 const struct elf_object *object, u32 offset,
			 char *out, size_t size)
{
	u64 remaining;

	if (offset >= object->strsz)
		return -ENOEXEC;
	remaining = object->strsz - offset;
	if (remaining < size)
		size = (size_t)remaining;
	return image_string(image, object->strtab + offset, out, size);
}

int object_has_load_range(const struct elf_object *object,
				 u64 start, u64 size, u32 required_flags)
{
	u16 i;
	u64 end;

	if (!size || start + size < start)
		return 0;
	end = start + size;
	for (i = 0; i < object->phnum; i++) {
		const struct elf64_phdr *ph = &object->phdrs[i];
		u64 seg_start;
		u64 seg_end;

		if (ph->type != ELF_PT_LOAD || (ph->flags & required_flags) !=
		    required_flags)
			continue;
		seg_start = object->bias + ph->vaddr;
		seg_end = seg_start + ph->memsz;
		if (start >= seg_start && end <= seg_end)
			return 1;
	}
	return 0;
}

int read_file(const char *path, int require_exec,
		     struct inode **inode_out, u64 *size)
{
	struct inode *inode = vfs_lookup_path(path, ramfs_root());

	if (!inode || !S_ISREG(inode->mode))
		return -ENOENT;
	if (security_inode_permission(inode, MAY_READ |
				      (require_exec ? MAY_EXEC : 0)) < 0)
		return -EACCES;
	if (!inode->size || inode->size > (u64)(~(size_t)0))
		return -EFBIG;
	*inode_out = inode;
	*size = inode->size;
	return 0;
}

static int file_read_full(struct inode *inode, void *buf, u64 len, u64 pos)
{
	u8 *out = buf;

	while (len) {
		size_t chunk = len > 65536 ? 65536 : (size_t)len;
		ssize_t ret = vfs_read(inode, out, chunk, pos);

		if (ret <= 0)
			return -EIO;
		out += ret;
		pos += (u64)ret;
		len -= (u64)ret;
	}
	return 0;
}

int map_object(struct exec_image *image, struct elf_object *object,
		      u32 slot)
{
	struct elf64_ehdr header;
	u64 minimum = ~0ULL;
	u64 maximum = 0;
	u64 module_base = USER_CODE_BASE + (u64)slot * USER_MODULE_SPAN;
	u64 load_start;
	u16 i;
	int has_dynamic = 0;

	if (object->file_size < sizeof(header))
		return -ENOEXEC;
	if (file_read_full(object->inode, &header, sizeof(header), 0) < 0)
		return -EIO;
	if (header.ident[0] != 0x7f || header.ident[1] != 'E' ||
	    header.ident[2] != 'L' || header.ident[3] != 'F' ||
	    header.ident[4] != ELF_CLASS_64 ||
	    header.ident[5] != ELF_DATA_LSB ||
	    header.ident[6] != ELF_VERSION_CURRENT ||
	    header.type != ELF_ET_DYN || header.machine != ELF_EM_X86_64 ||
	    header.version != ELF_VERSION_CURRENT ||
	    header.ehsize != sizeof(header) ||
	    header.phentsize != sizeof(struct elf64_phdr) ||
	    !header.phnum || header.phnum > ELF_PHDR_MAX)
		return -ENOEXEC;
	if (header.phoff > object->file_size ||
	    (u64)header.phnum * header.phentsize >
		    object->file_size - header.phoff)
		return -ENOEXEC;

	object->phnum = header.phnum;
	for (i = 0; i < object->phnum; i++) {
		struct elf64_phdr *ph = &object->phdrs[i];

		if (file_read_full(object->inode, ph, sizeof(*ph),
				   header.phoff + (u64)i * header.phentsize) < 0)
			return -EIO;
		if (ph->type == ELF_PT_INTERP)
			return -ENOTSUP;
		if (ph->type == ELF_PT_DYNAMIC)
			has_dynamic = 1;
		if (ph->type != ELF_PT_LOAD)
			continue;
		if (ph->memsz < ph->filesz ||
		    ph->offset > object->file_size ||
		    ph->filesz > object->file_size - ph->offset ||
		    ph->vaddr + ph->memsz < ph->vaddr ||
		    ph->vaddr + ph->memsz > USER_MODULE_SPAN ||
		    ph->align > 0x200000 ||
		    (ph->align > 1 && (ph->align & (ph->align - 1))) ||
		    (ph->align > 1 &&
		     ((ph->vaddr - ph->offset) & (ph->align - 1))))
			return -ENOEXEC;
		if (ph->memsz && ph->vaddr < minimum)
			minimum = ph->vaddr;
		if (ph->vaddr + ph->memsz > maximum)
			maximum = ph->vaddr + ph->memsz;
	}
	if (minimum == ~0ULL || maximum <= minimum ||
	    maximum > USER_MODULE_SPAN)
		return -ENOEXEC;

	load_start = minimum & PAGE_MASK;
	object->bias = module_base - load_start;
	if (object->bias + maximum >= USER_STACK_BASE)
		return -ENOEXEC;

	for (i = 0; i < object->phnum; i++) {
		const struct elf64_phdr *ph = &object->phdrs[i];
		u64 start;
		u64 end;
		u64 first;
		u64 page_offset;
		u64 page;
		u64 copied;
		int lazy = 0;

		if (ph->type != ELF_PT_LOAD || !ph->memsz)
			continue;
		start = object->bias + ph->vaddr;
		end = start + ph->memsz;
		first = start & PAGE_MASK;
		page_offset = start & (PAGE_SIZE - 1);
		if ((ph->flags & (ELF_PF_X | ELF_PF_W)) == ELF_PF_X &&
		    ph->offset >= page_offset && image->lazy_count < ELF_LAZY_MAX) {
			u32 l;

			lazy = 1;
			for (page = first; page < end; page += PAGE_SIZE) {
				if (image_page_index(image, page) >= 0) {
					lazy = 0;
					break;
				}
			}
			for (l = 0; l < image->lazy_count && lazy; l++) {
				if (first < image->lazy[l].end &&
				    end > image->lazy[l].start)
					lazy = 0;
			}
		}
		if (lazy) {
			struct exec_lazy *seg = &image->lazy[image->lazy_count++];

			seg->start = first;
			seg->end = end;
			seg->file_offset = ph->offset - page_offset;
			seg->filesz = ph->filesz + page_offset;
			seg->inode = object->inode;
			seg->flags = VMM_USER | VMM_EXEC;
			continue;
		}
		for (page = start & PAGE_MASK; page < end;
		     page += PAGE_SIZE) {
			int ret = image_map_page(image, page, VMM_EXEC);

			if (ret < 0)
				return ret;
		}
		for (copied = 0; copied < ph->filesz;) {
			u64 virt = start + copied;
			u64 phys = rust_vmm_translate(image->space,
						      virt & PAGE_MASK);
			u64 offset = virt & (PAGE_SIZE - 1);
			u64 chunk = PAGE_SIZE - offset;

			if (!phys)
				return -EFAULT;
			if (chunk > ph->filesz - copied)
				chunk = ph->filesz - copied;
			if (file_read_full(object->inode,
					   (void *)(uintptr_t)(phys + offset),
					   chunk, ph->offset + copied) < 0)
				return -EIO;
			copied += chunk;
		}
	}
	object->entry = object->bias + header.entry;
	if (header.entry >= USER_MODULE_SPAN ||
	    (slot == 0 &&
	     !object_has_load_range(object, object->entry, 1, ELF_PF_X)) ||
	    (header.entry &&
	     !object_has_load_range(object, object->entry, 1, ELF_PF_X)))
		return -ENOEXEC;
	if (!has_dynamic)
		return -ENOEXEC;
	return 0;
}
