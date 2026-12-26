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
