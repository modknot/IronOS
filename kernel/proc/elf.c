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

#define ELF_CLASS_64 2
#define ELF_DATA_LSB 1
#define ELF_VERSION_CURRENT 1
#define ELF_ET_DYN 3
#define ELF_EM_X86_64 62
#define ELF_PT_LOAD 1
#define ELF_PT_DYNAMIC 2
#define ELF_PT_INTERP 3
#define ELF_PT_TLS 7
#define ELF_PF_X 1
#define ELF_PF_W 2
#define ELF_PF_R 4
#define ELF_SHN_UNDEF 0
#define ELF_STB_WEAK 2
#define ELF_R_X86_64_64 1
#define ELF_R_X86_64_GLOB_DAT 6
#define ELF_R_X86_64_JUMP_SLOT 7
#define ELF_R_X86_64_RELATIVE 8
#define ELF_R_X86_64_DTPMOD64 16
#define ELF_R_X86_64_DTPOFF64 17
#define ELF_R_X86_64_TPOFF64 18
#define ELF_R_X86_64_DTPOFF32 19
#define ELF_R_X86_64_TPOFF32 23
#define ELF_DT_NULL 0
#define ELF_DT_NEEDED 1
#define ELF_DT_HASH 4
#define ELF_DT_STRTAB 5
#define ELF_DT_SYMTAB 6
#define ELF_DT_RELA 7
#define ELF_DT_RELASZ 8
#define ELF_DT_RELAENT 9
#define ELF_DT_STRSZ 10
#define ELF_DT_SYMENT 11
#define ELF_DT_PLTRELSZ 2
#define ELF_DT_PLTREL 20
#define ELF_DT_JMPREL 23
#define ELF_DT_REL 17
#define ELF_DT_RELSZ 18
#define ELF_DT_TEXTREL 22
#define ELF_DT_VERSYM 0x6ffffff0
#define ELF_DT_SONAME 14
#define ELF_DT_VERDEF 0x6ffffffc
#define ELF_DT_VERDEFNUM 0x6ffffffd
#define ELF_DT_VERNEED 0x6ffffffe
#define ELF_DT_VERNEEDNUM 0x6fffffff

struct elf64_verneed {
	u16 vn_version;
	u16 vn_cnt;
	u32 vn_file;
	u32 vn_aux;
	u32 vn_next;
};

struct elf64_vernaux {
	u32 vna_hash;
	u16 vna_flags;
	u16 vna_other;
	u32 vna_name;
	u32 vna_next;
};

struct elf64_verdef {
	u16 vd_version;
	u16 vd_flags;
	u16 vd_ndx;
	u16 vd_cnt;
	u32 vd_hash;
	u32 vd_aux;
	u32 vd_next;
};

struct elf64_verdaux {
	u32 vda_name;
	u32 vda_next;
};

#define ELF_PHDR_MAX 16
#define ELF_NEEDED_MAX 16
#define ELF_NAME_MAX 1023
#define ELF_PAGE_INIT 64
#define ELF_PAGE_MAX (1u << 22)
#define ELF_STACK_PAGES USER_STACK_PAGES
#define ELF_OBJECT_MAX USER_MODULE_MAX
#define ELF_LAZY_MAX 8
#define ELF_START_MAX_ARGS 32
#define ELF_STACK_BYTES (PAGE_SIZE * ELF_STACK_PAGES)

struct user_start_header {
	char magic[8];
	u32 version;
	u32 size;
	u32 uid;
	u32 gid;
	u32 page_size;
	u32 argc;
	u32 heap_pages;
	u32 reserved;
	u64 base;
	u64 execfn;
};

_Static_assert(sizeof(struct user_start_header) == 56,
	       "startup header layout must match include/ironos/start.h");

struct elf64_ehdr {
	u8 ident[16];
	u16 type;
	u16 machine;
	u32 version;
	u64 entry;
	u64 phoff;
	u64 shoff;
	u32 flags;
	u16 ehsize;
	u16 phentsize;
	u16 phnum;
	u16 shentsize;
	u16 shnum;
	u16 shstrndx;
};

struct elf64_phdr {
	u32 type;
	u32 flags;
	u64 offset;
	u64 vaddr;
	u64 paddr;
	u64 filesz;
	u64 memsz;
	u64 align;
};

struct elf64_dyn {
	s64 tag;
	u64 value;
};

struct elf64_sym {
	u32 name;
	u8 info;
	u8 other;
	u16 shndx;
	u64 value;
	u64 size;
};

struct elf64_rela {
	u64 offset;
	u64 info;
	s64 addend;
};

struct image_page {
	u64 virt;
	u64 phys;
};

struct exec_lazy {
	u64 start;
	u64 end;
	u64 file_offset;
	u64 filesz;
	struct inode *inode;
	u32 flags;
};

struct exec_image {
	u64 space;
	u32 page_count;
	u32 page_cap;
	u32 refs;
	struct image_page *pages;
	struct user_vma_table *vmas;
	char path[PATH_MAX];
	u64 heap_end;
	u32 lazy_count;
	struct exec_lazy lazy[ELF_LAZY_MAX];
};

struct elf_object {
	char path[PATH_MAX];
	struct inode *inode;
	u64 file_size;
	u64 bias;
	u64 entry;
	struct elf64_phdr phdrs[ELF_PHDR_MAX];
	u16 phnum;
	u32 needed[ELF_NEEDED_MAX];
	u32 needed_count;
	u64 strtab;
	u64 strsz;
	u64 symtab;
	u64 syment;
	u64 hash;
	u64 rela;
	u64 rela_size;
	u64 rela_ent;
	u64 jmprel;
	u64 pltrel_size;
	u64 pltrel;
	u64 versym;
	u64 verdef;
	u64 verneed;
	u32 verdefnum;
	u32 verneednum;
	u32 soname;
	u32 symbol_count;
	u32 tls_memsz;
	u32 tls_align;
	u64 tls_offset;
};

static int file_read_full(struct inode *inode, void *buf, u64 len, u64 pos);

static void exec_image_release(struct task *task)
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

static int image_page_index(const struct exec_image *image, u64 virt)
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

static int image_map_page(struct exec_image *image, u64 virt, u32 flags)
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

static int image_copy_to(struct exec_image *image, u64 virt,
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

static int image_copy_from(struct exec_image *image, void *dst,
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

static int image_read_u32(struct exec_image *image, u64 virt, u32 *out)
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

static int object_string(struct exec_image *image,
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

static int object_has_load_range(const struct elf_object *object,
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

static int read_file(const char *path, int require_exec,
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

static int map_object(struct exec_image *image, struct elf_object *object,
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

static int parse_dynamic(struct exec_image *image, struct elf_object *object)
{
	u16 i;
	u64 dyn_address = 0;
	u64 dyn_size = 0;
	u64 offset;
	int terminated = 0;

	for (i = 0; i < object->phnum; i++) {
		if (object->phdrs[i].type == ELF_PT_DYNAMIC) {
			dyn_address = object->bias + object->phdrs[i].vaddr;
			dyn_size = object->phdrs[i].filesz;
		} else if (object->phdrs[i].type == ELF_PT_TLS &&
			   object->phdrs[i].memsz) {
			u64 align = object->phdrs[i].align;

			if (object->phdrs[i].filesz > object->phdrs[i].memsz ||
			    object->phdrs[i].memsz > (64U * 1024U) ||
			    (align && (align & (align - 1))) || align > 4096)
				return -ENOEXEC;
			if (!align)
				align = 1;
			object->tls_memsz = (u32)object->phdrs[i].memsz;
			object->tls_align = (u32)align;
			object->tls_offset = (object->tls_memsz + align - 1) &
					     ~(align - 1);
		}
	}
	if (!dyn_address || !dyn_size ||
	    dyn_size % sizeof(struct elf64_dyn))
		return -ENOEXEC;

	for (offset = 0; offset < dyn_size;
	     offset += sizeof(struct elf64_dyn)) {
		struct elf64_dyn dyn;

		if (image_copy_from(image, &dyn, dyn_address + offset,
				    sizeof(dyn)) < 0)
			return -ENOEXEC;
		if (dyn.tag == ELF_DT_NULL) {
			terminated = 1;
			break;
		}
		switch (dyn.tag) {
		case ELF_DT_NEEDED:
			if (object->needed_count == ELF_NEEDED_MAX)
				return -E2BIG;
			object->needed[object->needed_count++] =
				(u32)dyn.value;
			break;
		case ELF_DT_STRTAB: object->strtab = object->bias + dyn.value; break;
		case ELF_DT_STRSZ: object->strsz = dyn.value; break;
		case ELF_DT_SYMTAB: object->symtab = object->bias + dyn.value; break;
		case ELF_DT_SYMENT: object->syment = dyn.value; break;
		case ELF_DT_HASH: object->hash = object->bias + dyn.value; break;
		case ELF_DT_RELA: object->rela = object->bias + dyn.value; break;
		case ELF_DT_RELASZ: object->rela_size = dyn.value; break;
		case ELF_DT_RELAENT: object->rela_ent = dyn.value; break;
		case ELF_DT_JMPREL: object->jmprel = object->bias + dyn.value; break;
		case ELF_DT_PLTRELSZ: object->pltrel_size = dyn.value; break;
		case ELF_DT_PLTREL: object->pltrel = dyn.value; break;
		case ELF_DT_SONAME: object->soname = (u32)dyn.value; break;
		case ELF_DT_VERSYM: object->versym = object->bias + dyn.value; break;
		case ELF_DT_VERDEF: object->verdef = object->bias + dyn.value; break;
		case ELF_DT_VERDEFNUM: object->verdefnum = (u32)dyn.value; break;
		case ELF_DT_VERNEED: object->verneed = object->bias + dyn.value; break;
		case ELF_DT_VERNEEDNUM: object->verneednum = (u32)dyn.value; break;
		case ELF_DT_REL:
		case ELF_DT_RELSZ:
		case ELF_DT_TEXTREL:
			return -ENOTSUP;
		default:
			break;
		}
	}
	if (!terminated || !object->strtab || !object->strsz ||
	    !object->symtab || object->syment != sizeof(struct elf64_sym) ||
	    !object->hash)
		return -ENOEXEC;
	{
		u32 buckets;
		u64 hash_size;
		u64 symbol_size;

		if (image_read_u32(image, object->hash, &buckets) < 0 ||
		    image_read_u32(image, object->hash + 4,
				   &object->symbol_count) < 0 ||
		    !buckets || !object->symbol_count ||
		    object->symbol_count > 65536)
			return -ENOEXEC;
		hash_size = 8 + ((u64)buckets + object->symbol_count) *
			    sizeof(u32);
		symbol_size = (u64)object->symbol_count * object->syment;
		if (!object_has_load_range(object, object->hash, hash_size,
					   ELF_PF_R) ||
		    !object_has_load_range(object, object->strtab, object->strsz,
					   ELF_PF_R) ||
		    !object_has_load_range(object, object->symtab, symbol_size,
					   ELF_PF_R))
			return -ENOEXEC;
	}
	if (object->rela_size &&
	    (object->rela_ent != sizeof(struct elf64_rela) ||
	     object->rela_size % object->rela_ent ||
	     !object_has_load_range(object, object->rela,
				    object->rela_size, ELF_PF_R)))
		return -ENOEXEC;
	if (object->pltrel_size &&
	    (object->pltrel != 7 ||
	     object->pltrel_size % sizeof(struct elf64_rela) ||
	     !object_has_load_range(object, object->jmprel,
				    object->pltrel_size, ELF_PF_R)))
		return -ENOTSUP;
	return 0;
}

static int object_index(struct elf_object *objects, u32 count,
			const char *path)
{
	u32 i;

	for (i = 0; i < count; i++) {
		if (!strcmp(objects[i].path, path))
			return (int)i;
	}
	return -1;
}

static int load_object(struct exec_image *image, struct elf_object *objects,
		       u32 *object_count, const char *path, int require_exec,
		       u32 *result)
{
	struct elf_object *object;
	u32 slot = *object_count;
	int existing = object_index(objects, slot, path);
	int ret;

	if (existing >= 0) {
		*result = (u32)existing;
		return 0;
	}
	if (slot >= ELF_OBJECT_MAX)
		return -E2BIG;
	object = &objects[slot];
	memset(object, 0, sizeof(*object));
	if (strlen(path) >= sizeof(object->path))
		return -ENAMETOOLONG;
	strcpy(object->path, path);
	ret = read_file(path, require_exec, &object->inode, &object->file_size);
	if (ret < 0)
		return ret;
	*object_count = slot + 1;
	ret = map_object(image, object, slot);
	if (ret < 0)
		return ret;
	ret = parse_dynamic(image, object);
	if (ret < 0)
		return ret;
	*result = slot;
	return 0;
}

static int load_dependencies(struct exec_image *image,
			     struct elf_object *objects, u32 *object_count)
{
	u32 current = 0;

	while (current < *object_count) {
		struct elf_object *object = &objects[current];
		u32 needed[ELF_NEEDED_MAX];
		u32 count = object->needed_count;
		u32 i;

		memcpy(needed, object->needed, count * sizeof(needed[0]));
		for (i = 0; i < count; i++) {
			char name[ELF_NAME_MAX + 1];
			char path[PATH_MAX];
			u32 index;
			int ret;
			u32 j;

			if (object_string(image, object, needed[i], name,
					  sizeof(name)) < 0 ||
			    !name[0] || strchr(name, '/') ||
			    strstr(name, ".."))
				return -ENOEXEC;
			for (j = 0; name[j]; j++) {
				if (!(name[j] >= 'a' && name[j] <= 'z') &&
				    !(name[j] >= 'A' && name[j] <= 'Z') &&
				    !(name[j] >= '0' && name[j] <= '9') &&
				    name[j] != '.' && name[j] != '_' &&
				    name[j] != '-' )
					return -ENOEXEC;
			}
			snprintf(path, sizeof(path), "/iron/libs/%s", name);
			ret = load_object(image, objects, object_count,
					  path, 0, &index);
			if (ret < 0) {
				printk("exec: dependency %s unavailable (%d)\n",
				       name, ret);
				return ret;
			}
		}
		current++;
	}
	return 0;
}

static int find_symbol_ex(struct exec_image *image,
			  struct elf_object *objects, u32 object_count,
			  const char *name, u64 *value, int *weak_undefined,
			  u32 *def_object, u32 *def_symbol)
{
	u32 i;

	*weak_undefined = 0;
	for (i = 0; i < object_count; i++) {
		struct elf_object *object = &objects[i];
		u32 symbol_index;

		for (symbol_index = 0; symbol_index < object->symbol_count;
		     symbol_index++) {
			struct elf64_sym sym;
			char symbol_name[ELF_NAME_MAX + 1];
			u64 address = object->symtab +
				      (u64)symbol_index * object->syment;

			if (image_copy_from(image, &sym, address,
					    sizeof(sym)) < 0 ||
			    sym.name >= object->strsz)
				return -ENOEXEC;
			if (sym.shndx == ELF_SHN_UNDEF) {
				if ((sym.info >> 4) == ELF_STB_WEAK &&
				    object_string(image, object, sym.name,
						  symbol_name,
						  sizeof(symbol_name)) == 0 &&
				    !strcmp(symbol_name, name))
					*weak_undefined = 1;
				continue;
			}
			if (object_string(image, object, sym.name, symbol_name,
					  sizeof(symbol_name)) < 0)
				return -ENOEXEC;
			if (!strcmp(symbol_name, name)) {
				*value = object->bias + sym.value;
				if (def_object)
					*def_object = i;
				if (def_symbol)
					*def_symbol = symbol_index;
				return 0;
			}
		}
	}
	return -ENOENT;
}

static int find_symbol(struct exec_image *image,
		       struct elf_object *objects, u32 object_count,
		       const char *name, u64 *value, int *weak_undefined)
{
	return find_symbol_ex(image, objects, object_count, name, value,
			      weak_undefined, 0, 0);
}

static int read_versym(struct exec_image *image, struct elf_object *object,
		       u32 symbol, u16 *out)
{
	u64 address;
	u16 value;
	int ret;

	if (!object->versym || symbol >= object->symbol_count)
		return -ENOENT;
	address = object->versym + (u64)symbol * sizeof(value);
	if (!object_has_load_range(object, address, sizeof(value), ELF_PF_R))
		return -ENOEXEC;
	ret = image_copy_from(image, &value, address, sizeof(value));
	if (ret < 0)
		return ret;
	*out = value;
	return 0;
}

static int verneed_name(struct exec_image *image, struct elf_object *object,
			u16 index, char *name, size_t size)
{
	u64 ptr = object->verneed;
	u32 i;
	int guard = 0;

	if (!ptr || !object->verneednum)
		return -ENOENT;
	for (i = 0; i < object->verneednum && guard++ < 256; i++) {
		struct elf64_verneed need;
		u64 aux;
		int j;

		if (!object_has_load_range(object, ptr, sizeof(need),
					   ELF_PF_R) ||
		    image_copy_from(image, &need, ptr, sizeof(need)) < 0)
			return -ENOEXEC;
		aux = ptr + need.vn_aux;
		for (j = 0; j < need.vn_cnt; j++) {
			struct elf64_vernaux vna;

			if (!aux || !object_has_load_range(object, aux,
							   sizeof(vna),
							   ELF_PF_R) ||
			    image_copy_from(image, &vna, aux, sizeof(vna)) < 0)
				return -ENOEXEC;
			if (vna.vna_other == index) {
				if (object_string(image, object, vna.vna_name,
						  name, size) < 0)
					return -ENOEXEC;
				return 0;
			}
			if (!vna.vna_next)
				break;
			aux += vna.vna_next;
		}
		if (!need.vn_next)
			break;
		ptr += need.vn_next;
	}
	return -ENOENT;
}

static int verdef_name(struct exec_image *image, struct elf_object *object,
		       u16 index, char *name, size_t size)
{
	u64 ptr = object->verdef;
	u32 i;
	int guard = 0;

	if (!ptr || !object->verdefnum)
		return -ENOENT;
	for (i = 0; i < object->verdefnum && guard++ < 256; i++) {
		struct elf64_verdef def;
		struct elf64_verdaux vda;
		u64 aux;

		if (!object_has_load_range(object, ptr, sizeof(def),
					   ELF_PF_R) ||
		    image_copy_from(image, &def, ptr, sizeof(def)) < 0)
			return -ENOEXEC;
		if (def.vd_ndx == index) {
			aux = ptr + def.vd_aux;
			if (!def.vd_cnt || !aux ||
			    !object_has_load_range(object, aux, sizeof(vda),
						   ELF_PF_R) ||
			    image_copy_from(image, &vda, aux, sizeof(vda)) < 0)
				return -ENOEXEC;
			if (object_string(image, object, vda.vda_name,
					  name, size) < 0)
				return -ENOEXEC;
			return 0;
		}
		if (!def.vd_next)
			break;
		ptr += def.vd_next;
	}
	return -ENOENT;
}

static int check_symbol_version(struct exec_image *image,
				struct elf_object *consumer, u32 symbol,
				struct elf_object *provider, u32 def_symbol)
{
	u16 raw;
	u16 index;
	char want[ELF_NAME_MAX + 1];
	char have[ELF_NAME_MAX + 1];
	int ret;

	ret = read_versym(image, consumer, symbol, &raw);
	if (ret < 0)
		return ret;
	index = raw & 0x7fff;
	if (index <= 1)
		return 0;
	ret = verneed_name(image, consumer, index, want, sizeof(want));
	if (ret < 0)
		return -ENOEXEC;
	ret = read_versym(image, provider, def_symbol, &raw);
	if (ret < 0)
		return -ENOENT;
	index = raw & 0x7fff;
	if (index <= 1)
		return -ENOENT;
	ret = verdef_name(image, provider, index, have, sizeof(have));
	if (ret < 0)
		return -ENOENT;
	if (strcmp(want, have)) {
		printk("exec: symbol version mismatch: need %s, have %s\n",
		       want, have);
		return -ENOENT;
	}
	return 0;
}

static int relocate_table(struct exec_image *image,
			  struct elf_object *objects, u32 object_count,
			  struct elf_object *object, u64 table, u64 size)
{
	u64 offset;

	for (offset = 0; offset < size; offset += sizeof(struct elf64_rela)) {
		struct elf64_rela rela;
		u32 type;
		u32 symbol;
		u64 target;
		u64 value;
		int weak_undefined = 0;

		if (image_copy_from(image, &rela, table + offset,
				    sizeof(rela)) < 0)
			return -ENOEXEC;
		type = (u32)rela.info;
		symbol = (u32)(rela.info >> 32);
		target = object->bias + rela.offset;
		if (!object_has_load_range(object, target, sizeof(u64),
					   ELF_PF_W))
			return -ENOEXEC;
		if (type == ELF_R_X86_64_RELATIVE) {
			if (symbol)
				return -ENOEXEC;
			value = object->bias + rela.addend;
		} else if (type == ELF_R_X86_64_DTPMOD64) {
			if (!object->tls_memsz || symbol >= object->symbol_count)
				return -ENOEXEC;
			value = 1;
		} else if (type == ELF_R_X86_64_DTPOFF64 ||
			   type == ELF_R_X86_64_TPOFF64 ||
			   type == ELF_R_X86_64_DTPOFF32 ||
			   type == ELF_R_X86_64_TPOFF32) {
			struct elf64_sym sym;
			u64 sym_addr;
			s64 tlsval;

			if (!object->tls_offset || symbol >= object->symbol_count)
				return -ENOEXEC;
			sym_addr = object->symtab + (u64)symbol * object->syment;
			if (image_copy_from(image, &sym, sym_addr,
					    sizeof(sym)) < 0)
				return -ENOEXEC;
			tlsval = (s64)sym.value + (s64)rela.addend;
			if (type == ELF_R_X86_64_TPOFF64 ||
			    type == ELF_R_X86_64_TPOFF32)
				tlsval -= (s64)object->tls_offset;
			value = (u64)tlsval;
			if (type == ELF_R_X86_64_DTPOFF32 ||
			    type == ELF_R_X86_64_TPOFF32) {
				u32 out = (u32)tlsval;

				if (image_copy_to(image, target, &out,
						  sizeof(out)) < 0)
					return -EFAULT;
				continue;
			}
		} else if (type == ELF_R_X86_64_64 ||
			   type == ELF_R_X86_64_GLOB_DAT ||
			   type == ELF_R_X86_64_JUMP_SLOT) {
			struct elf64_sym sym;
			char name[ELF_NAME_MAX + 1];
			u64 sym_addr = object->symtab +
				       (u64)symbol * object->syment;
			u32 def_object = 0;
			u32 def_symbol = 0;

			if (symbol >= object->symbol_count ||
			    image_copy_from(image, &sym, sym_addr,
					    sizeof(sym)) < 0 ||
			    object_string(image, object, sym.name, name,
					  sizeof(name)) < 0)
				return -ENOEXEC;
			if (!name[0]) {
				value = 0;
			} else if (find_symbol_ex(image, objects, object_count,
						  name, &value,
						  &weak_undefined, &def_object,
						  &def_symbol) < 0) {
				if (!weak_undefined) {
					printk("exec: unresolved symbol %s in %s\n",
					       name, object->path);
					return -ENOENT;
				}
				value = 0;
			} else if (object->versym) {
				int vret = check_symbol_version(image, object,
								symbol,
								&objects[def_object],
								def_symbol);

				if (vret < 0) {
					printk("exec: %s: versioned symbol %s unavailable (%d)\n",
					       object->path, name, vret);
					return vret;
				}
			}
			value += rela.addend;
		} else {
			return -ENOTSUP;
		}
		if (image_copy_to(image, target, &value, sizeof(value)) < 0)
			return -EFAULT;
	}
	return 0;
}

static int relocate_objects(struct exec_image *image,
			    struct elf_object *objects, u32 object_count)
{
	u32 i;

	for (i = 0; i < object_count; i++) {
		struct elf_object *object = &objects[i];
		int ret;

		if (object->rela_size) {
			ret = relocate_table(image, objects, object_count, object,
					     object->rela, object->rela_size);
			if (ret < 0)
				return ret;
		}
		if (object->pltrel_size) {
			ret = relocate_table(image, objects, object_count, object,
					     object->jmprel,
					     object->pltrel_size);
			if (ret < 0)
				return ret;
		}
	}
	return 0;
}

static int protect_image(struct exec_image *image,
			 struct elf_object *objects, u32 object_count)
{
	u32 page_index;

	for (page_index = 0; page_index < image->page_count; page_index++) {
		u64 page = image->pages[page_index].virt;
		u32 flags = VMM_USER;
		u32 object_index;

		for (object_index = 0; object_index < object_count;
		     object_index++) {
			struct elf_object *object = &objects[object_index];
			u16 i;

			for (i = 0; i < object->phnum; i++) {
				const struct elf64_phdr *ph = &object->phdrs[i];
				u64 start;
				u64 end;

				if (ph->type != ELF_PT_LOAD || !ph->memsz)
					continue;
				start = object->bias + ph->vaddr;
				end = start + ph->memsz;
				if (page >= (start & PAGE_MASK) &&
				    page < ((end + PAGE_SIZE - 1) & PAGE_MASK)) {
					if (ph->flags & ELF_PF_W)
						flags |= VMM_WRITE;
					if (ph->flags & ELF_PF_X)
						flags |= VMM_EXEC;
				}
			}
		}
		if (rust_vmm_protect(image->space, page, flags) < 0)
			return -EFAULT;
	}
	return 0;
}

static void free_objects(struct elf_object *objects, u32 object_count)
{
	(void)objects;
	(void)object_count;
}

static int stack_push_string(u8 *data, u64 *offset, const char *text,
			     u64 *addr)
{
	u64 len = strlen(text) + 1;

	if (len > *offset)
		return -E2BIG;
	*offset -= len;
	memcpy(data + *offset, text, (size_t)len);
	*addr = USER_STACK_BASE + *offset;
	return 0;
}

static int build_user_start(u8 *data, const char *path, int argc,
			    char **argv, const struct security_cred *cred,
			    u64 exec_base, u64 *rsp, u64 *start)
{
	struct user_start_header header;
	u64 arg_addr[ELF_START_MAX_ARGS];
	u64 *argv_slots;
	u64 offset = ELF_STACK_BYTES;
	u64 reserve;
	u64 header_off;
	int i;
	int ret;

	if (argc < 0 || argc >= ELF_START_MAX_ARGS)
		return -E2BIG;

	for (i = argc - 1; i >= 0; i--) {
		if (!argv || !argv[i])
			return -EINVAL;
		ret = stack_push_string(data, &offset, argv[i], &arg_addr[i]);
		if (ret < 0)
			return ret;
	}

	memset(&header, 0, sizeof(header));
	memcpy(header.magic, "IRONSTAR", 8);
	header.version = 2;
	header.size = sizeof(header);
	header.uid = cred->uid;
	header.gid = cred->gid;
	header.page_size = PAGE_SIZE;
	header.argc = (u32)argc;
	header.heap_pages = USER_HEAP_PAGES;
	header.base = exec_base;
	ret = stack_push_string(data, &offset, path, &header.execfn);
	if (ret < 0)
		return ret;

	offset &= ~15ULL;
	reserve = sizeof(header) + (u64)(argc + 1) * sizeof(u64);
	if (offset < reserve + 16 + 256)
		return -E2BIG;
	offset -= reserve;
	offset &= ~15ULL;
	header_off = offset;

	memcpy(data + header_off, &header, sizeof(header));
	argv_slots = (u64 *)(uintptr_t)(data + header_off + sizeof(header));
	for (i = 0; i < argc; i++)
		argv_slots[i] = arg_addr[i];
	argv_slots[argc] = 0;

	*start = USER_STACK_BASE + header_off;
	/* SysV entry convention: RSP is 8 mod 16 at function entry. */
	*rsp = USER_STACK_BASE + header_off - 8;
	return 0;
}

int user_exec_stdio(const char *path, int argc, char **argv, u32 parent_pid,
		    const struct task_stdio *stdio)
{
	struct exec_image *image;
	struct elf_object *objects;
	struct security_cred *cred = security_current_cred();
	struct security_cred exec_cred;
	struct inode *main_inode;
	u32 object_count = 0;
	u32 main_index;
	u64 entry;
	u64 stack;
	u64 user_start;
	u8 *stack_image = 0;
	u32 i;
	int ret;
	struct task *task;
	char task_name[TASK_NAME_LEN];

	if (!path || !cred)
		return -EINVAL;
	exec_cred = *cred;
	main_inode = vfs_lookup_path(path, ramfs_root());
	if (main_inode && S_ISREG(main_inode->mode)) {
		if (main_inode->mode & S_ISUID) {
			exec_cred.uid = main_inode->uid;
			if (exec_cred.uid == 0)
				exec_cred.caps = SECURITY_ROOT_CAPS;
			else if (cred->uid != 0)
				exec_cred.caps = 0;
		}
		if (main_inode->mode & S_ISGID)
			exec_cred.gid = main_inode->gid;
	}
	cred = &exec_cred;
	objects = kzalloc(sizeof(*objects) * ELF_OBJECT_MAX);
	if (!objects)
		return -ENOMEM;
	image = kzalloc(sizeof(*image));
	if (!image) {
		kfree(objects);
		return -ENOMEM;
	}
	image->refs = 1;
	strncpy(image->path, path, sizeof(image->path) - 1);
	image->path[sizeof(image->path) - 1] = '\0';
	image->space = rust_vmm_create();
	image->vmas = user_vma_create();
	if (!image->space || !image->vmas) {
		if (image->space)
			rust_vmm_destroy(image->space);
		user_vma_destroy(image->vmas);
		kfree(image);
		kfree(objects);
		return -ENOMEM;
	}

	ret = load_object(image, objects, &object_count, path, 1, &main_index);
	if (ret < 0)
		goto fail;
	ret = load_dependencies(image, objects, &object_count);
	if (ret < 0)
		goto fail;
	ret = relocate_objects(image, objects, object_count);
	if (ret < 0)
		goto fail;

	stack = 0;
	user_start = 0;
	for (i = 0; i < ELF_STACK_PAGES; i++) {
		u64 virt = USER_STACK_BASE + (u64)i * PAGE_SIZE;

		ret = image_map_page(image, virt, 0);
		if (ret < 0)
			goto fail;
		if (rust_vmm_protect(image->space, virt,
				     VMM_USER | VMM_WRITE) < 0) {
			ret = -EFAULT;
			goto fail;
		}
	}
	stack_image = kzalloc(ELF_STACK_BYTES);
	if (!stack_image) {
		ret = -ENOMEM;
		goto fail;
	}
	ret = build_user_start(stack_image, path, argc, argv, cred,
			       objects[main_index].bias, &stack, &user_start);
	if (ret < 0) {
		kfree(stack_image);
		stack_image = 0;
		goto fail;
	}
	ret = image_copy_to(image, USER_STACK_BASE, stack_image,
			    ELF_STACK_BYTES);
	kfree(stack_image);
	stack_image = 0;
	if (ret < 0)
		goto fail;
	ret = protect_image(image, objects, object_count);
	if (ret < 0)
		goto fail;
	for (i = 0; i < ELF_STACK_PAGES; i++) {
		u64 virt = USER_STACK_BASE + (u64)i * PAGE_SIZE;

		if (rust_vmm_protect(image->space, virt,
				     VMM_USER | VMM_WRITE) < 0) {
			ret = -EFAULT;
			goto fail;
		}
	}

	entry = objects[main_index].entry;
	strncpy(task_name, vfs_basename(path), sizeof(task_name) - 1);
	task_name[sizeof(task_name) - 1] = '\0';
	free_objects(objects, object_count);
	kfree(objects);
	objects = NULL;
	object_count = 0;

	task = task_create_user(image->space, entry, stack, user_start,
				0, 0, image, cred, stdio, exec_image_release,
				task_name, parent_pid);
	if (!task) {
		ret = -EAGAIN;
		goto fail;
	}
	printk("exec: started %s as pid %u\n", path, task->pid);
	return (int)task->pid;

fail:
	if (objects) {
		free_objects(objects, object_count);
		kfree(objects);
	}
	for (i = 0; i < image->page_count; i++)
		free_pages(image->pages[i].phys, 1);
	if (image->space)
		rust_vmm_destroy(image->space);
	user_vma_destroy(image->vmas);
	kfree(image->pages);
	kfree(image);
	printk("exec: %s rejected or could not be loaded (%d)\n", path, ret);
	return ret;
}

int user_exec_waited(const char *path, int argc, char **argv, u32 parent_pid)
{
	return user_exec_stdio(path, argc, argv, parent_pid, 0);
}

int user_exec(const char *path, int argc, char **argv)
{
	return user_exec_waited(path, argc, argv, TASK_PARENT_NONE);
}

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
