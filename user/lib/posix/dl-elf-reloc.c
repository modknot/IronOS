/* SPDX-License-Identifier: GPL-2.0 */
#include <dlfcn.h>
#include <ironos/start.h>
#include <ironos/native.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#include "dl-internal.h"
#include "posix-tls.h"

#include "dl-elf-internal.h"
#include "dl-internal.h"
#include "posix-tls.h"

static uint32_t sysv_hash(const char *name)
{
	uint32_t h = 0;
	uint32_t g;

	while (*name) {
		h = (h << 4) + (unsigned char)*name++;
		g = h & 0xf0000000u;
		if (g)
			h ^= g >> 24;
		h &= ~g;
	}
	return h;
}

static int exportable(const struct dl_object *obj, uint32_t idx)
{
	const struct elf64_sym *sym;
	uint32_t bind;
	uint32_t vis;

	if (idx >= obj->nsyms)
		return 0;
	sym = &obj->symtab[idx];
	if (sym->shndx == SHN_UNDEF || sym->name >= obj->strsz)
		return 0;
	bind = sym->info >> 4;
	vis = sym->other & 3;
	if (bind != STB_GLOBAL && bind != STB_WEAK && bind != STB_GNU_UNIQUE)
		return 0;
	if (vis == 2 || vis == 3)
		return 0;
	return 1;
}

static int sym_match(const struct dl_object *obj, uint32_t idx, const char *name)
{
	return exportable(obj, idx) &&
	       !strcmp(obj->strtab + obj->symtab[idx].name, name);
}

static const struct elf64_sym *find_symbol(const struct dl_object *obj,
					   const char *name,
					   uint32_t *binding_out)
{
	if (obj->hash) {
		uint32_t nbucket = obj->hash[0];
		uint32_t idx = obj->hash[2 + (sysv_hash(name) % nbucket)];
		const uint32_t *chains = obj->hash + 2 + nbucket;

		for (uint32_t steps = 0; idx && steps < obj->nsyms; steps++) {
			if (idx >= obj->nsyms)
				break;
			if (sym_match(obj, idx, name)) {
				if (binding_out)
					*binding_out = obj->symtab[idx].info >> 4;
				return &obj->symtab[idx];
			}
			idx = chains[idx];
		}
		return 0;
	}
	if (obj->gnu_hash) {
		const uint32_t *gh = obj->gnu_hash;
		uint32_t nbuckets = gh[0];
		uint32_t symoffset = gh[1];
		uint32_t bloom_size = gh[2];
		uint32_t bloom_shift = gh[3];
		const uint64_t *bloom = (const uint64_t *)(const void *)(gh + 4);
		const uint32_t *buckets =
			(const uint32_t *)(const void *)(bloom + bloom_size);
		const uint32_t *chains = buckets + nbuckets;
		uint32_t h = 0;
		uint32_t g;
		uint32_t idx;
		uint64_t word;
		uint64_t mask;

		for (const char *p = name; *p; p++) {
			h ^= (unsigned char)*p;
			h *= 16777619u;
		}
		word = bloom[(h / 64) % bloom_size];
		mask = (1ULL << (h % 64)) |
		       (1ULL << ((h >> bloom_shift) % 64));
		if ((word & mask) != mask)
			return 0;
		idx = buckets[h % nbuckets];
		if (idx < symoffset)
			return 0;
		for (; idx < obj->nsyms; idx++) {
			uint32_t chain = chains[idx - symoffset];

			if ((chain | 1u) == (h | 1u) &&
			    sym_match(obj, idx, name)) {
				if (binding_out)
					*binding_out = obj->symtab[idx].info >> 4;
				return &obj->symtab[idx];
			}
			if (chain & 1u)
				break;
		}
		(void)g;
	}
	return 0;
}

static uint64_t lookup_global_def(const char *name,
				  struct dl_object **def_obj,
				  const struct elf64_sym **def_sym)
{
	uint64_t weak = 0;
	struct dl_object *weak_obj = 0;
	const struct elf64_sym *weak_sym = 0;

	for (int i = 0; i < DL_MAX; i++) {
		struct dl_object *obj = &dl_objects[i];
		const struct elf64_sym *sym;
		uint32_t bind = 0;

		if (!obj->used)
			continue;
		sym = find_symbol(obj, name, &bind);
		if (!sym || sym->shndx == SHN_UNDEF)
			continue;
		if (bind != STB_WEAK) {
			if (def_obj)
				*def_obj = obj;
			if (def_sym)
				*def_sym = sym;
			return obj->base + sym->value;
		}
		if (!weak) {
			weak = obj->base + sym->value;
			weak_obj = obj;
			weak_sym = sym;
		}
	}
	if (def_obj)
		*def_obj = weak_obj;
	if (def_sym)
		*def_sym = weak_sym;
	return weak;
}

static uint64_t lookup_global(const char *name, uint32_t *binding)
{
	struct dl_object *def_obj = 0;
	const struct elf64_sym *def_sym = 0;
	uint64_t value = lookup_global_def(name, &def_obj, &def_sym);

	if (binding)
		*binding = def_sym ? (def_sym->info >> 4) : 0;
	return value;
}

static int apply_tls_reloc(struct dl_object *obj, uint32_t type,
			   uint32_t sym_idx, int64_t addend, uint64_t place)
{
	struct dl_object *def_obj = 0;
	const struct elf64_sym *sym = 0;
	uint64_t off;
	uint64_t value;

	if (sym_idx) {
		uint32_t bind;
		uint32_t vis;

		if (sym_idx >= obj->nsyms)
			return -1;
		sym = &obj->symtab[sym_idx];
		bind = sym->info >> 4;
		vis = sym->other & 3;
		if (sym->shndx != SHN_UNDEF &&
		    (bind == STB_LOCAL || vis == 2 || vis == 3)) {
			def_obj = obj;
		} else {
			const char *name;

			if (sym->name >= obj->strsz)
				return -1;
			name = obj->strtab + sym->name;
			if (!lookup_global_def(name, &def_obj, &sym)) {
				dl_error_set("undefined TLS symbol: %s", name);
				return -1;
			}
		}
	} else {
		def_obj = obj;
	}
	if (!def_obj || !def_obj->tls_modid) {
		dl_error_set("TLS relocation for non-TLS object");
		return -1;
	}
	off = sym ? sym->value : 0;
	switch (type) {
	case R_X86_64_DTPMOD64:
		value = def_obj->tls_modid;
		memcpy((void *)(uintptr_t)place, &value, 8);
		break;
	case R_X86_64_DTPOFF64:
		value = off + (uint64_t)addend;
		memcpy((void *)(uintptr_t)place, &value, 8);
		break;
	case R_X86_64_TPOFF64:
		value = off + (uint64_t)addend - def_obj->tls_offset;
		memcpy((void *)(uintptr_t)place, &value, 8);
		break;
	case R_X86_64_DTPOFF32: {
		int64_t v = (int64_t)off + addend;
		int32_t out = (int32_t)v;

		memcpy((void *)(uintptr_t)place, &out, 4);
		break;
	}
	case R_X86_64_TPOFF32: {
		int64_t v = (int64_t)off + addend -
			    (int64_t)def_obj->tls_offset;
		int32_t out = (int32_t)v;

		memcpy((void *)(uintptr_t)place, &out, 4);
		break;
	}
	default:
		return -1;
	}
	return 0;
}

static int apply_rela_table(struct dl_object *obj,
			    const struct elf64_rela *table, uint64_t size)
{
	uint64_t count = size / sizeof(*table);

	for (uint64_t i = 0; i < count; i++) {
		const struct elf64_rela *r = &table[i];
		uint32_t type = (uint32_t)(r->info & 0xffffffffu);
		uint32_t sym_idx = (uint32_t)(r->info >> 32);
		uint64_t place = obj->base + r->offset;
		uint64_t value = 0;
		uint64_t addend = (uint64_t)r->addend;
		const struct elf64_sym *sym = 0;

		if (type == R_X86_64_NONE)
			continue;
		if (type == R_X86_64_DTPMOD64 || type == R_X86_64_DTPOFF64 ||
		    type == R_X86_64_TPOFF64 || type == R_X86_64_DTPOFF32 ||
		    type == R_X86_64_TPOFF32) {
			if (apply_tls_reloc(obj, type, sym_idx, r->addend,
					    place) < 0)
				return -1;
			continue;
		}
		if (sym_idx) {
			uint32_t bind;
			uint32_t vis;
			const char *sym_name;

			if (sym_idx >= obj->nsyms)
				return -1;
			sym = &obj->symtab[sym_idx];
			bind = sym->info >> 4;
			vis = sym->other & 3;
			if (sym->shndx != SHN_UNDEF &&
			    (bind == STB_LOCAL || vis == 2 || vis == 3)) {
				value = obj->base + sym->value;
			} else {
				if (sym->name >= obj->strsz)
					return -1;
				sym_name = obj->strtab + sym->name;
				value = lookup_global(sym_name, 0);
				if (!value && !(sym->shndx == SHN_UNDEF &&
						bind == STB_WEAK)) {
					dl_error_set("undefined symbol: %s",
						     sym_name);
					return -1;
				}
			}
		}
		switch (type) {
		case R_X86_64_RELATIVE:
			value = obj->base + addend;
			memcpy((void *)(uintptr_t)place, &value, 8);
			break;
		case R_X86_64_64:
			value += addend;
			memcpy((void *)(uintptr_t)place, &value, 8);
			break;
		case R_X86_64_GLOB_DAT:
		case R_X86_64_JUMP_SLOT:
			memcpy((void *)(uintptr_t)place, &value, 8);
			break;
		case R_X86_64_PC32: {
			int64_t rel = (int64_t)value + r->addend -
				      (int64_t)place;
			int32_t out = (int32_t)rel;

			if (rel < -2147483648LL || rel > 2147483647LL)
				return -1;
			memcpy((void *)(uintptr_t)place, &out, 4);
			break;
		}
		case R_X86_64_32:
		case R_X86_64_32S: {
			uint64_t full = value + addend;
			uint32_t out = (uint32_t)full;

			if (type == R_X86_64_32S && (int64_t)(int32_t)out != (int64_t)full)
				return -1;
			memcpy((void *)(uintptr_t)place, &out, 4);
			break;
		}
		case R_X86_64_IRELATIVE: {
			uint64_t (*resolver)(void) = (uint64_t (*)(void))(uintptr_t)
				(obj->base + addend);

			value = resolver();
			memcpy((void *)(uintptr_t)place, &value, 8);
			break;
		}
		case R_X86_64_COPY: {
			if (!sym || sym->size > 0) {
				uint64_t dst = place;
				uint64_t n = sym ? sym->size : 0;

				if (value && n)
					memcpy((void *)(uintptr_t)dst,
					       (const void *)(uintptr_t)value,
					       (size_t)n);
			}
			break;
		}
		default:
			dl_error_set("unsupported relocation type %u", type);
			return -1;
		}
	}
	return 0;
}

static int relocate_object(struct dl_object *obj)
{
	if (obj->is_main || obj->relocated)
		return 0;
	if (obj->rela && obj->rela_size &&
	    apply_rela_table(obj, obj->rela, obj->rela_size) < 0)
		return -1;
	if (obj->jmprel && obj->jmprel_size &&
	    apply_rela_table(obj, obj->jmprel, obj->jmprel_size) < 0)
		return -1;
	obj->relocated = 1;
	return 0;
}

static int protect_object(struct dl_object *obj)
{
	uint64_t page = obj->map_base;
	uint64_t end = obj->map_base + obj->map_span;
	int run_prot = -1;
	uint64_t run_start = 0;

	if (obj->is_main || !obj->map_span)
		return 0;
	while (page < end) {
		int prot = 0;

		for (int i = 0; i < obj->segment_count; i++) {
			const struct dl_segment *seg = &obj->seg[i];
			uint64_t seg_start = obj->base + seg->vaddr;
			uint64_t seg_end = seg_start + seg->memsz;

			if (page < seg_end && page + 4096 > seg_start) {
				if (seg->flags & PF_R)
					prot |= PROT_READ;
				if (seg->flags & PF_W)
					prot |= PROT_WRITE;
				if (seg->flags & PF_X)
					prot |= PROT_EXEC;
			}
		}
		if (run_prot < 0) {
			run_prot = prot;
			run_start = page;
		} else if (prot != run_prot) {
			if (mprotect((void *)(uintptr_t)run_start,
				     (size_t)(page - run_start), run_prot) < 0) {
				dl_error_set("mprotect failed: %s", strerror(errno));
				return -1;
			}
			run_prot = prot;
			run_start = page;
		}
		page += 4096;
	}
	if (run_prot >= 0 &&
	    mprotect((void *)(uintptr_t)run_start, (size_t)(end - run_start),
		     run_prot) < 0) {
		dl_error_set("mprotect failed: %s", strerror(errno));
		return -1;
	}
	return 0;
}

static void run_constructors(struct dl_object *obj)
{
	void (*init)(void);

	if (obj->init_addr) {
		init = (void (*)(void))(uintptr_t)obj->init_addr;
		init();
	}
	for (uint64_t i = 0; i < obj->init_array_count; i++) {
		uint64_t fn = obj->init_array[i];

		if (fn)
			((void (*)(void))(uintptr_t)fn)();
	}
}

static int find_object_index(void *handle)
{
	if (handle == RTLD_DEFAULT || handle == RTLD_NEXT)
		return -1;
	for (int i = 0; i < DL_MAX; i++) {
		if (dl_objects[i].used && (void *)&dl_objects[i] == handle)
			return i;
	}
	return -2;
}

void *dl_core_open(const char *name, int flags)
{
	char path[192];
	int root = -1;
	int new_list[DL_MAX];
	int new_count = 0;

	(void)flags;
	if (!name) {
		if (init_main_object() < 0)
			return 0;
		dl_objects[0].refs++;
		return &dl_objects[0];
	}
	if (!*name || make_lib_path(name, path, sizeof(path)) < 0) {
		dl_error_set("invalid library name: %s", name ? name : "");
		return 0;
	}
	if (init_main_object() < 0)
		return 0;
	if (load_graph(path, &root) < 0)
		return 0;
	for (int i = 1; i < DL_MAX; i++) {
		struct dl_object *o = &dl_objects[i];

		if (!o->used || o->is_main || o->relocated)
			continue;
		new_list[new_count++] = i;
	}
	for (int i = 0; i < new_count; i++) {
		struct dl_object *o = &dl_objects[new_list[i]];

		if (o->tls_memsz &&
		    posix_tls_add_module(o->tls_image, (size_t)o->tls_filesz,
					 (size_t)o->tls_memsz,
					 (size_t)o->tls_align,
					 &o->tls_modid, &o->tls_offset) < 0) {
			dl_error_set("static TLS reserve exhausted");
			for (int j = 0; j < i; j++)
				posix_tls_remove_module(dl_objects[new_list[j]].tls_modid);
			unload_new_objects(new_list, new_count);
			return 0;
		}
	}
	for (int i = 0; i < new_count; i++) {
		if (relocate_object(&dl_objects[new_list[i]]) < 0) {
			for (int j = 0; j < new_count; j++)
				posix_tls_remove_module(dl_objects[new_list[j]].tls_modid);
			unload_new_objects(new_list, new_count);
			return 0;
		}
	}
	for (int i = 0; i < new_count; i++) {
		if (protect_object(&dl_objects[new_list[i]]) < 0) {
			for (int j = 0; j < new_count; j++)
				posix_tls_remove_module(dl_objects[new_list[j]].tls_modid);
			unload_new_objects(new_list, new_count);
			return 0;
		}
	}
	(void)pthread_self();
	for (int i = 0; i < new_count; i++) {
		struct dl_object *o = &dl_objects[new_list[i]];
		void *tp = ironos_get_fs_base();

		if (o->tls_modid && tp)
			posix_tls_init_module(tp, o->tls_modid);
	}
	for (int i = new_count - 1; i >= 0; i--)
		run_constructors(&dl_objects[new_list[i]]);
	return &dl_objects[root];
}

void *dl_core_sym(void *handle, const char *name)
{
	int idx;
	uint64_t value;

	if (!name || !*name) {
		dl_error_set("empty symbol name");
		return 0;
	}
	if (init_main_object() < 0)
		return 0;
	idx = find_object_index(handle);
	if (idx == -2) {
		dl_error_set("invalid library handle");
		return 0;
	}
	if (idx >= 0) {
		const struct elf64_sym *sym = find_symbol(&dl_objects[idx], name, 0);

		if (sym && sym->shndx != SHN_UNDEF)
			return (void *)(uintptr_t)(dl_objects[idx].base + sym->value);
	}
	value = lookup_global(name, 0);
	if (!value) {
		dl_error_set("symbol not found: %s", name);
		return 0;
	}
	return (void *)(uintptr_t)value;
}

int dl_core_close(void *handle)
{
	int idx = find_object_index(handle);

	if (idx < 0) {
		if (handle == RTLD_DEFAULT)
			return 0;
		dl_error_set("invalid library handle");
		return -1;
	}
	if (dl_objects[idx].refs > 0)
		dl_objects[idx].refs--;
	return 0;
}
