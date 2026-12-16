/* SPDX-License-Identifier: GPL-2.0 */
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
#define ELF_PF_X 1
#define ELF_PF_W 2
#define ELF_PF_R 4
#define ELF_SHN_UNDEF 0
#define ELF_STB_WEAK 2
#define ELF_R_X86_64_64 1
#define ELF_R_X86_64_GLOB_DAT 6
#define ELF_R_X86_64_JUMP_SLOT 7
#define ELF_R_X86_64_RELATIVE 8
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
#define ELF_DT_VERDEF 0x6ffffffc
#define ELF_DT_VERNEED 0x6ffffffe
#define ELF_AT_NULL 0
#define ELF_AT_PHDR 3
#define ELF_AT_PHENT 4
#define ELF_AT_PHNUM 5
#define ELF_AT_PAGESZ 6
#define ELF_AT_BASE 7
#define ELF_AT_FLAGS 8
#define ELF_AT_ENTRY 9
#define ELF_AT_UID 11
#define ELF_AT_EUID 12
#define ELF_AT_GID 13
#define ELF_AT_EGID 14
#define ELF_AT_SECURE 23
#define ELF_AT_RANDOM 25
#define ELF_AT_EXECFN 31

#define ELF_PHDR_MAX 16
#define ELF_NEEDED_MAX 16
#define ELF_NAME_MAX 127
#define ELF_PAGE_MAX 4096
#define ELF_STACK_PAGES USER_STACK_PAGES
#define ELF_OBJECT_MAX USER_MODULE_MAX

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

struct exec_image {
	u64 space;
	u32 page_count;
	struct image_page *pages;
};

struct elf_object {
	char path[PATH_MAX];
	u8 *file;
	u64 file_size;
	u64 bias;
	u64 entry;
	u64 phdr_addr;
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
	u32 symbol_count;
};

static void exec_image_release(struct task *task)
{
	struct exec_image *image = task->user_data;
	u32 i;

	if (!image)
		return;
	if (image->space)
		rust_vmm_destroy(image->space);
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

static int image_map_page(struct exec_image *image, u64 virt, u32 flags)
{
	u64 page = virt & PAGE_MASK;
	u64 phys;

	if (image_page_index(image, page) >= 0)
		return 0;
	if (image->page_count >= ELF_PAGE_MAX)
		return -E2BIG;

	phys = alloc_pages(1);
	if (!phys)
		return -ENOMEM;
	memset((void *)(uintptr_t)phys, 0, PAGE_SIZE);
	if (rust_vmm_map(image->space, page, phys,
			 flags | VMM_USER | VMM_WRITE) < 0) {
		free_pages(phys, 1);
		return -ENOMEM;
	}
	image->pages[image->page_count].virt = page;
	image->pages[image->page_count].phys = phys;
	image->page_count++;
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

static int image_copy_from(const struct exec_image *image, void *dst,
			   u64 virt, u64 len)
{
	u8 *output = dst;

	while (len) {
		u64 phys = rust_vmm_translate(image->space, virt);
		u64 offset = virt & (PAGE_SIZE - 1);
		u64 count = PAGE_SIZE - offset;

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

static int image_read_u32(const struct exec_image *image, u64 virt, u32 *out)
{
	return image_copy_from(image, out, virt, sizeof(*out));
}

static int image_string(const struct exec_image *image, u64 virt,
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

static int object_string(const struct exec_image *image,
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
		     u8 **buffer, u64 *size)
{
	struct inode *inode = vfs_lookup_path(path, ramfs_root());
	u64 pos = 0;
	u8 *data;

	if (!inode || !S_ISREG(inode->mode))
		return -ENOENT;
	if (security_inode_permission(inode, MAY_READ |
				      (require_exec ? MAY_EXEC : 0)) < 0)
		return -EACCES;
	if (!inode->size || inode->size > (u64)(~(size_t)0))
		return -EFBIG;
	data = kmalloc((size_t)inode->size);
	if (!data)
		return -ENOMEM;

	while (pos < inode->size) {
		size_t count = (size_t)(inode->size - pos);
		ssize_t ret;

		if (count > 2048)
			count = 2048;
		ret = vfs_read(inode, data + pos, count, pos);
		if (ret <= 0) {
			kfree(data);
			return ret < 0 ? (int)ret : -EIO;
		}
		pos += (u64)ret;
	}
	*buffer = data;
	*size = inode->size;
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
	memcpy(&header, object->file, sizeof(header));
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

		memcpy(ph, object->file + header.phoff +
		       (u64)i * header.phentsize, sizeof(*ph));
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
		u64 page;

		if (ph->type != ELF_PT_LOAD || !ph->memsz)
			continue;
		start = object->bias + ph->vaddr;
		end = start + ph->memsz;
		for (page = start & PAGE_MASK; page < end;
		     page += PAGE_SIZE) {
			int ret = image_map_page(image, page, VMM_EXEC);

			if (ret < 0)
				return ret;
		}
		if (ph->filesz &&
		    image_copy_to(image, start, object->file + ph->offset,
				  ph->filesz) < 0)
			return -EFAULT;
	}
	object->entry = object->bias + header.entry;
	object->phdr_addr = 0;
	for (i = 0; i < object->phnum; i++) {
		const struct elf64_phdr *ph = &object->phdrs[i];

		if (ph->type == ELF_PT_LOAD && header.phoff >= ph->offset &&
		    header.phoff < ph->offset + ph->filesz) {
			object->phdr_addr = object->bias + ph->vaddr +
					    (header.phoff - ph->offset);
			break;
		}
	}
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
			break;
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
		case ELF_DT_REL:
		case ELF_DT_RELSZ:
		case ELF_DT_TEXTREL:
		case ELF_DT_VERSYM:
		case ELF_DT_VERDEF:
		case ELF_DT_VERNEED:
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
	ret = read_file(path, require_exec, &object->file, &object->file_size);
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
			snprintf(path, sizeof(path), "/posix/lib/%s", name);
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

static int find_symbol(struct exec_image *image,
		       struct elf_object *objects, u32 object_count,
		       const char *name, u64 *value, int *weak_undefined)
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
				return 0;
			}
		}
	}
	return -ENOENT;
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
		} else if (type == ELF_R_X86_64_64 ||
			   type == ELF_R_X86_64_GLOB_DAT ||
			   type == ELF_R_X86_64_JUMP_SLOT) {
			struct elf64_sym sym;
			char name[ELF_NAME_MAX + 1];
			u64 sym_addr = object->symtab +
				       (u64)symbol * object->syment;

			if (symbol >= object->symbol_count ||
			    image_copy_from(image, &sym, sym_addr,
					    sizeof(sym)) < 0 ||
			    object_string(image, object, sym.name, name,
					  sizeof(name)) < 0)
				return -ENOEXEC;
			if (!name[0]) {
				value = 0;
			} else if (find_symbol(image, objects, object_count,
					       name, &value,
					       &weak_undefined) < 0) {
				if (!weak_undefined)
					return -ENOENT;
				value = 0;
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
	u32 i;

	for (i = 0; i < object_count; i++)
		kfree(objects[i].file);
}

#define ELF_STACK_SIZE ((u64)ELF_STACK_PAGES * PAGE_SIZE)
#define ELF_STACK_ARG_MAX 32

struct user_stack {
	u8 *data;
	u64 offset;
};

static int user_stack_push(struct user_stack *stack, const void *data, u64 size,
			   u64 *address)
{
	if (stack->offset < size)
		return -E2BIG;
	stack->offset -= size;
	memcpy(stack->data + stack->offset, data, (size_t)size);
	if (address)
		*address = USER_STACK_BASE + stack->offset;
	return 0;
}

static int user_stack_push_string(struct user_stack *stack, const char *string,
				  u64 *address)
{
	return user_stack_push(stack, string, strlen(string) + 1, address);
}

static void user_stack_write(u8 *data, u64 *offset, u64 value)
{
	memcpy(data + *offset, &value, sizeof(value));
	*offset += sizeof(value);
}

static u64 stack_read_tsc(void)
{
	u32 low;
	u32 high;

	__asm__ volatile("rdtsc" : "=a"(low), "=d"(high));
	return ((u64)high << 32) | low;
}

static int build_user_stack(struct exec_image *image,
			    const struct elf_object *main, const char *path,
			    int argc, char **argv,
			    const struct security_cred *cred, u64 *stack_pointer)
{
	u64 auxv_type[16];
	u64 auxv_value[16];
	u64 argv_address[ELF_STACK_ARG_MAX];
	u8 random[16];
	struct user_stack stack;
	u64 random_address;
	u64 execfn_address;
	u64 aux_count = 0;
	u64 cells;
	u64 cursor;
	u64 i;
	u8 *data;
	u64 tsc;
	int ret;

	if (argc < 1 || argc > ELF_STACK_ARG_MAX)
		return -EINVAL;
	data = kzalloc((size_t)ELF_STACK_SIZE);
	if (!data)
		return -ENOMEM;
	stack.data = data;
	stack.offset = ELF_STACK_SIZE;
	ret = -E2BIG;

	for (i = 0; i < (u64)argc; i++) {
		if (user_stack_push_string(&stack, argv[i], &argv_address[i]) < 0)
			goto out;
	}
	tsc = stack_read_tsc();
	for (i = 0; i < 2; i++) {
		u64 value = tsc * (i + 1) + (stack_read_tsc() << (i * 8));
		u32 j;

		for (j = 0; j < 8; j++)
			random[i * 8 + j] = (u8)(value >> (j * 8));
	}
	if (user_stack_push(&stack, random, sizeof(random), &random_address) < 0)
		goto out;
	if (user_stack_push_string(&stack, path, &execfn_address) < 0)
		goto out;

	/* The x86-64 psABI expects %rsp to be 16-byte aligned at _start. */
	stack.offset &= ~0xFULL;

#define ELF_AUX(type, value) \
	do { \
		auxv_type[aux_count] = (type); \
		auxv_value[aux_count] = (u64)(value); \
		aux_count++; \
	} while (0)
	ELF_AUX(ELF_AT_PHDR, main->phdr_addr);
	ELF_AUX(ELF_AT_PHENT, sizeof(struct elf64_phdr));
	ELF_AUX(ELF_AT_PHNUM, main->phnum);
	ELF_AUX(ELF_AT_PAGESZ, PAGE_SIZE);
	ELF_AUX(ELF_AT_BASE, 0);
	ELF_AUX(ELF_AT_FLAGS, 0);
	ELF_AUX(ELF_AT_ENTRY, main->entry);
	ELF_AUX(ELF_AT_UID, cred->uid);
	ELF_AUX(ELF_AT_EUID, cred->uid);
	ELF_AUX(ELF_AT_GID, cred->gid);
	ELF_AUX(ELF_AT_EGID, cred->gid);
	ELF_AUX(ELF_AT_SECURE, 0);
	ELF_AUX(ELF_AT_RANDOM, random_address);
	ELF_AUX(ELF_AT_EXECFN, execfn_address);
	ELF_AUX(ELF_AT_NULL, 0);
#undef ELF_AUX

	cells = 1 + (u64)argc + 1 + 1 + aux_count * 2;
	if (stack.offset < cells * sizeof(u64))
		goto out;
	cursor = (stack.offset - cells * sizeof(u64)) & ~0xFULL;
	user_stack_write(data, &cursor, (u64)argc);
	for (i = 0; i < (u64)argc; i++)
		user_stack_write(data, &cursor, argv_address[i]);
	user_stack_write(data, &cursor, 0);
	user_stack_write(data, &cursor, 0);
	for (i = 0; i < aux_count; i++) {
		user_stack_write(data, &cursor, auxv_type[i]);
		user_stack_write(data, &cursor, auxv_value[i]);
	}
	*stack_pointer = USER_STACK_BASE +
			 ((stack.offset - cells * sizeof(u64)) & ~0xFULL);
	ret = image_copy_to(image, USER_STACK_BASE, data, ELF_STACK_SIZE);
out:
	kfree(data);
	return ret;
}

int user_exec(const char *path, int argc, char **argv)
{
	struct exec_image *image;
	struct elf_object *objects;
	struct security_cred *cred = security_current_cred();
	u32 object_count = 0;
	u32 main_index;
	u64 entry;
	u64 stack = 0;
	u32 i;
	int ret;
	struct task *task;
	char task_name[TASK_NAME_LEN];

	if (!path || !cred)
		return -EINVAL;
	objects = kzalloc(sizeof(*objects) * ELF_OBJECT_MAX);
	if (!objects)
		return -ENOMEM;
	image = kzalloc(sizeof(*image));
	if (!image) {
		kfree(objects);
		return -ENOMEM;
	}
	image->pages = kmalloc(sizeof(*image->pages) * ELF_PAGE_MAX);
	if (!image->pages) {
		kfree(image);
		kfree(objects);
		return -ENOMEM;
	}
	image->space = rust_vmm_create();
	if (!image->space) {
		kfree(image->pages);
		kfree(image);
		kfree(objects);
		return -ENOMEM;
	}

	for (u64 addr = 0; addr < 0x40000000ULL; addr += 0x200000ULL) {
		if (rust_vmm_map_2m(image->space, addr, addr,
				    VMM_WRITE | VMM_EXEC) < 0) {
			ret = -ENOMEM;
			goto fail;
		}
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
	ret = build_user_stack(image, &objects[main_index], path, argc, argv,
			       cred, &stack);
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

	task = task_create_user(image->space, entry, stack,
				0, 0, image, cred, exec_image_release,
				task_name);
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
	kfree(image->pages);
	kfree(image);
	printk("exec: %s rejected or could not be loaded (%d)\n", path, ret);
	return ret;
}
