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

struct dl_object dl_objects[DL_MAX];
static int dl_main_ready;
static char dl_error_buf[192];
static int dl_error_pending;

_Static_assert(sizeof(struct elf64_ehdr) == 64, "ehdr layout");
_Static_assert(sizeof(struct elf64_phdr) == 56, "phdr layout");
_Static_assert(sizeof(struct elf64_dyn) == 16, "dyn layout");
_Static_assert(sizeof(struct elf64_sym) == 24, "sym layout");
_Static_assert(sizeof(struct elf64_rela) == 24, "rela layout");

void dl_error_clear(void)
{
	dl_error_pending = 0;
	dl_error_buf[0] = '\0';
}

void dl_error_set(const char *fmt, ...)
{
	va_list ap;

	va_start(ap, fmt);
	vsnprintf(dl_error_buf, sizeof(dl_error_buf), fmt, ap);
	va_end(ap);
	dl_error_pending = 1;
}

const char *dl_error_take(void)
{
	if (!dl_error_pending)
		return 0;
	dl_error_pending = 0;
	return dl_error_buf;
}

static const char *path_basename(const char *path)
{
	const char *slash = path;

	while (*path) {
		if (*path == '/')
			slash = path + 1;
		path++;
	}
	return slash;
}

static int valid_simple_name(const char *name)
{
	size_t len = 0;
	int dot = 0;

	if (!name || !*name)
		return 0;
	if (strstr(name, ".."))
		return 0;
	for (; *name; name++) {
		len++;
		if (len >= DL_NAME_MAX)
			return 0;
		if (*name == '.') {
			dot = 1;
			continue;
		}
		if (!((*name >= 'a' && *name <= 'z') ||
		      (*name >= 'A' && *name <= 'Z') ||
		      (*name >= '0' && *name <= '9') ||
		      *name == '_' || *name == '-'))
			return 0;
	}
	return dot;
}

int make_lib_path(const char *name, char *out, size_t cap)
{
	if (valid_simple_name(name)) {
		if (snprintf(out, cap, "/iron/libs/%s", name) >= (int)cap)
			return -1;
		return 0;
	}
	if (name && name[0] == '/' && !strstr(name, "..") &&
	    strlen(name) < DL_NAME_MAX) {
		if (strlen(name) >= cap)
			return -1;
		strcpy(out, name);
		return 0;
	}
	return -1;
}

static int read_full(int fd, void *buf, size_t len, uint64_t off)
{
	uint8_t *out = buf;
	size_t done = 0;

	while (done < len) {
		ssize_t n;

		if (lseek(fd, (off_t)(off + done), SEEK_SET) < 0)
			return -1;
		n = read(fd, out + done, len - done);
		if (n <= 0)
			return -1;
		done += (size_t)n;
	}
	return 0;
}

static int copy_phdrs_from_memory(struct dl_object *obj, const void *ehp,
				  struct elf64_phdr *phdrs, uint16_t *phnum)
{
	const struct elf64_ehdr *eh = ehp;

	if (memcmp(eh->ident, "\x7f" "ELF", 4) != 0 ||
	    eh->ident[4] != 2 || eh->ident[5] != 1 ||
	    eh->machine != ELF_EM_X86_64 || eh->type != ELF_ET_DYN ||
	    eh->phentsize != sizeof(struct elf64_phdr) ||
	    !eh->phnum || eh->phnum > DL_PHDR_MAX)
		return -1;
	for (uint16_t i = 0; i < eh->phnum; i++)
		memcpy(&phdrs[i],
		       (const uint8_t *)(uintptr_t)obj->base +
			       eh->phoff + (uint64_t)i * sizeof(*phdrs),
		       sizeof(*phdrs));
	*phnum = eh->phnum;
	return 0;
}

static int parse_dynamic(struct dl_object *obj, const struct elf64_phdr *phdrs,
			 uint16_t phnum)
{
	const struct elf64_dyn *dyn = 0;
	uint64_t dyn_size = 0;
	uint32_t needed_off[DL_NEEDED_MAX];
	int needed_count = 0;
	uint32_t soname_off = 0;
	int has_soname = 0;
	uint64_t init_array_size = 0;
	uint64_t pltrel_kind = 7;
	uint64_t syment = sizeof(struct elf64_sym);
	int terminated = 0;

	for (uint16_t i = 0; i < phnum; i++) {
		if (phdrs[i].type == PT_TLS && phdrs[i].memsz) {
			if (phdrs[i].filesz > phdrs[i].memsz ||
			    phdrs[i].memsz > POSIX_TLS_RESERVE ||
			    (phdrs[i].align && phdrs[i].align > 4096))
				return -1;
			obj->tls_image = (const uint8_t *)(uintptr_t)
				(obj->base + phdrs[i].vaddr);
			obj->tls_filesz = phdrs[i].filesz;
			obj->tls_memsz = phdrs[i].memsz;
			obj->tls_align = phdrs[i].align ? phdrs[i].align : 1;
		}
	}
	for (uint16_t i = 0; i < phnum; i++) {
		if (phdrs[i].type == PT_DYNAMIC) {
			dyn = (const struct elf64_dyn *)(uintptr_t)
				(obj->base + phdrs[i].vaddr);
			dyn_size = phdrs[i].filesz;
			break;
		}
	}
	if (!dyn || !dyn_size || dyn_size % sizeof(*dyn))
		return -1;
	for (uint64_t off = 0; off < dyn_size && off / sizeof(*dyn) < 256;
	     off += sizeof(*dyn)) {
		const struct elf64_dyn *d = &dyn[off / sizeof(*dyn)];

		if (d->tag == DT_NULL) {
			terminated = 1;
			break;
		}
		switch (d->tag) {
		case DT_NEEDED:
			if (needed_count >= DL_NEEDED_MAX)
				return -1;
			needed_off[needed_count++] = (uint32_t)d->d.val;
			break;
		case DT_SONAME:
			soname_off = (uint32_t)d->d.val;
			has_soname = 1;
			break;
		case DT_STRTAB:
			obj->strtab = (const char *)(uintptr_t)(obj->base + d->d.ptr);
			break;
		case DT_STRSZ:
			obj->strsz = d->d.ptr;
			break;
		case DT_SYMTAB:
			obj->symtab = (const struct elf64_sym *)(uintptr_t)
				(obj->base + d->d.ptr);
			break;
		case DT_SYMENT:
			syment = d->d.ptr;
			break;
		case DT_HASH:
			obj->hash = (const uint32_t *)(uintptr_t)
				(obj->base + d->d.ptr);
			break;
		case DT_GNU_HASH:
			obj->gnu_hash = (const uint32_t *)(uintptr_t)
				(obj->base + d->d.ptr);
			break;
		case DT_RELA:
			obj->rela = (const struct elf64_rela *)(uintptr_t)
				(obj->base + d->d.ptr);
			break;
		case DT_RELASZ:
			obj->rela_size = d->d.ptr;
			break;
		case DT_RELAENT:
			if (d->d.ptr != sizeof(struct elf64_rela))
				return -1;
			break;
		case DT_JMPREL:
			obj->jmprel = (const struct elf64_rela *)(uintptr_t)
				(obj->base + d->d.ptr);
			break;
		case DT_PLTRELSZ:
			obj->jmprel_size = d->d.ptr;
			break;
		case DT_PLTREL:
			pltrel_kind = d->d.ptr;
			break;
		case DT_INIT:
			obj->init_addr = obj->base + d->d.ptr;
			break;
		case DT_INIT_ARRAY:
			obj->init_array = (const uint64_t *)(uintptr_t)
				(obj->base + d->d.ptr);
			break;
		case DT_INIT_ARRAYSZ:
			init_array_size = d->d.ptr;
			break;
		default:
			break;
		}
	}
	if (!terminated || !obj->strtab || !obj->strsz || !obj->symtab ||
	    syment != sizeof(struct elf64_sym) || pltrel_kind != 7)
		return -1;
	if (init_array_size % sizeof(uint64_t))
		return -1;
	obj->init_array_count = init_array_size / sizeof(uint64_t);
	if (obj->init_array_count && !obj->init_array)
		return -1;
	if (obj->rela_size % sizeof(struct elf64_rela) ||
	    obj->jmprel_size % sizeof(struct elf64_rela))
		return -1;
	if (obj->hash) {
		uint32_t nbucket = obj->hash[0];
		uint32_t nchain = obj->hash[1];

		if (!nbucket || !nchain || nbucket > (1u << 20) ||
		    nchain > (1u << 20))
			return -1;
		obj->nsyms = nchain;
	} else if (obj->gnu_hash) {
		const uint32_t *gh = obj->gnu_hash;
		uint32_t nbuckets = gh[0];
		uint32_t symoffset = gh[1];
		uint32_t bloom_size = gh[2];
		uint32_t max_sym = symoffset;
		const uint64_t *bloom;
		const uint32_t *buckets;

		if (!nbuckets || !bloom_size || nbuckets > (1u << 20) ||
		    bloom_size > (1u << 20))
			return -1;
		bloom = (const uint64_t *)(const void *)(gh + 4);
		buckets = (const uint32_t *)(const void *)(bloom + bloom_size);
		for (uint32_t i = 0; i < nbuckets; i++) {
			uint32_t idx = buckets[i];
			uint32_t chain_idx;
			uint32_t steps = 0;

			if (!idx)
				continue;
			if (idx < symoffset)
				return -1;
			chain_idx = idx - symoffset;
			for (;;) {
				uint32_t chain = buckets[nbuckets + chain_idx];

				if (idx >= (1u << 20) || steps++ > (1u << 20))
					return -1;
				if (idx + 1 > max_sym)
					max_sym = idx + 1;
				if (chain & 1)
					break;
				idx++;
				chain_idx++;
			}
		}
		obj->nsyms = max_sym;
	} else {
		return -1;
	}
	if (has_soname) {
		if (soname_off >= obj->strsz)
			return -1;
		strncpy(obj->soname, obj->strtab + soname_off,
			sizeof(obj->soname) - 1);
	}
	for (int i = 0; i < needed_count; i++) {
		if (needed_off[i] >= obj->strsz)
			return -1;
		obj->needed[obj->needed_count++] = obj->strtab + needed_off[i];
	}
	return 0;
}

static int map_file(struct dl_object *obj, const char *path)
{
	int fd;
	struct elf64_ehdr eh;
	struct elf64_phdr phdrs[DL_PHDR_MAX];
	uint16_t phnum;
	uint64_t min_vaddr = ~0ULL;
	uint64_t max_vaddr = 0;
	uint64_t map_base;
	void *map;
	int seg_count = 0;

	fd = open(path, O_RDONLY);
	if (fd < 0) {
		dl_error_set("open %s failed: %s", path, strerror(errno));
		return -1;
	}
	if (read_full(fd, &eh, sizeof(eh), 0) < 0 ||
	    memcmp(eh.ident, "\x7f" "ELF", 4) != 0 || eh.ident[4] != 2 ||
	    eh.ident[5] != 1 || eh.machine != ELF_EM_X86_64 ||
	    eh.type != ELF_ET_DYN || eh.phentsize != sizeof(struct elf64_phdr) ||
	    !eh.phnum || eh.phnum > DL_PHDR_MAX) {
		dl_error_set("%s is not an x86_64 shared object", path);
		close(fd);
		return -1;
	}
	phnum = eh.phnum;
	for (uint16_t i = 0; i < phnum; i++) {
		uint64_t start;
		uint64_t end;

		if (read_full(fd, &phdrs[i], sizeof(phdrs[i]),
			      eh.phoff + (uint64_t)i * sizeof(phdrs[i])) < 0) {
			dl_error_set("truncated program headers in %s", path);
			close(fd);
			return -1;
		}
		if (phdrs[i].type != PT_LOAD || !phdrs[i].memsz)
			continue;
		if (phdrs[i].filesz > phdrs[i].memsz ||
		    phdrs[i].vaddr + phdrs[i].memsz < phdrs[i].vaddr ||
		    phdrs[i].vaddr + phdrs[i].memsz > DL_SPAN_MAX ||
		    seg_count >= DL_SEG_MAX) {
			dl_error_set("bad load segment in %s", path);
			close(fd);
			return -1;
		}
		start = phdrs[i].vaddr & ~0xfffULL;
		end = (phdrs[i].vaddr + phdrs[i].memsz + 0xfffULL) & ~0xfffULL;
		if (start < min_vaddr)
			min_vaddr = start;
		if (end > max_vaddr)
			max_vaddr = end;
		seg_count++;
	}
	if (min_vaddr == ~0ULL || max_vaddr <= min_vaddr ||
	    max_vaddr - min_vaddr > DL_SPAN_MAX) {
		dl_error_set("%s has no usable load segments", path);
		close(fd);
		return -1;
	}
	map = mmap(0, (size_t)(max_vaddr - min_vaddr), PROT_READ | PROT_WRITE,
		   MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	if (map == MAP_FAILED) {
		dl_error_set("mmap %s failed: %s", path, strerror(errno));
		close(fd);
		return -1;
	}
	map_base = (uint64_t)(uintptr_t)map;
	obj->map_base = map_base;
	obj->map_span = max_vaddr - min_vaddr;
	obj->base = map_base - min_vaddr;
	obj->segment_count = 0;
	for (uint16_t i = 0; i < phnum; i++) {
		struct dl_segment *seg;
		uint64_t done = 0;

		if (phdrs[i].type != PT_LOAD || !phdrs[i].memsz)
			continue;
		seg = &obj->seg[obj->segment_count++];
		seg->vaddr = phdrs[i].vaddr;
		seg->memsz = phdrs[i].memsz;
		seg->flags = phdrs[i].flags;
		while (done < phdrs[i].filesz) {
			ssize_t n;
			size_t chunk = (size_t)(phdrs[i].filesz - done);

			if (lseek(fd, (off_t)(phdrs[i].offset + done), SEEK_SET) < 0) {
				dl_error_set("seek %s failed", path);
				goto fail_map;
			}
			n = read(fd, (void *)(uintptr_t)
				 (obj->base + phdrs[i].vaddr + done), chunk);
			if (n <= 0) {
				dl_error_set("read %s failed", path);
				goto fail_map;
			}
			done += (uint64_t)n;
		}
	}
	close(fd);
	if (parse_dynamic(obj, phdrs, phnum) < 0) {
		dl_error_set("%s has an unsupported dynamic section", path);
		goto fail_map_nofd;
	}
	return 0;

fail_map:
	close(fd);
fail_map_nofd:
	munmap((void *)(uintptr_t)map_base, (size_t)(max_vaddr - min_vaddr));
	obj->map_base = 0;
	obj->map_span = 0;
	obj->segment_count = 0;
	return -1;
}

int init_main_object(void)
{
	struct dl_object *obj = &dl_objects[0];
	struct elf64_phdr phdrs[DL_PHDR_MAX];
	uint16_t phnum;
	uint64_t base = ironos_program_base;

	if (dl_main_ready)
		return 0;
	memset(obj, 0, sizeof(*obj));
	if (!base) {
		dl_error_set("main program base is unknown");
		return -1;
	}
	obj->used = 1;
	obj->is_main = 1;
	obj->refs = 1;
	obj->base = base;
	strcpy(obj->path, "<main>");
	if (copy_phdrs_from_memory(obj, (const void *)(uintptr_t)base,
				   phdrs, &phnum) < 0 ||
	    parse_dynamic(obj, phdrs, phnum) < 0) {
		dl_error_set("main program ELF metadata is invalid");
		memset(obj, 0, sizeof(*obj));
		return -1;
	}
	obj->relocated = 1;
	dl_main_ready = 1;
	(void)posix_tls_register_main();
	return 0;
}

static int find_existing(const char *path, const char *name)
{
	const char *want_base = path_basename(path);

	for (int i = 0; i < DL_MAX; i++) {
		struct dl_object *o = &dl_objects[i];

		if (!o->used)
			continue;
		if (!strcmp(o->path, path))
			return i;
		if (o->soname[0] && name && !strcmp(o->soname, name))
			return i;
		if (name && !strcmp(path_basename(o->path), name))
			return i;
		if (!strcmp(path_basename(o->path), want_base))
			return i;
	}
	return -1;
}

static int alloc_object(void)
{
	for (int i = 1; i < DL_MAX; i++) {
		if (!dl_objects[i].used) {
			memset(&dl_objects[i], 0, sizeof(dl_objects[i]));
			dl_objects[i].used = 1;
			dl_objects[i].refs = 1;
			return i;
		}
	}
	return -1;
}

void unload_new_objects(const int *new_list, int new_count)
{
	for (int i = 0; i < new_count; i++) {
		struct dl_object *o = &dl_objects[new_list[i]];

		if (o->map_base && o->map_span)
			munmap((void *)(uintptr_t)o->map_base,
			       (size_t)o->map_span);
		memset(o, 0, sizeof(*o));
	}
}

int load_graph(const char *path, int *root_idx)
{
	int queue[DL_MAX];
	int new_list[DL_MAX];
	int qhead = 0;
	int qtail = 0;
	int new_count = 0;
	int idx;

	if (init_main_object() < 0)
		return -1;
	idx = find_existing(path, 0);
	if (idx >= 0) {
		dl_objects[idx].refs++;
		*root_idx = idx;
		return 0;
	}
	idx = alloc_object();
	if (idx < 0) {
		dl_error_set("too many shared objects loaded");
		return -1;
	}
	if (strlen(path) >= sizeof(dl_objects[idx].path)) {
		dl_error_set("shared object path is too long");
		dl_objects[idx].used = 0;
		return -1;
	}
	strcpy(dl_objects[idx].path, path);
	if (map_file(&dl_objects[idx], path) < 0) {
		dl_objects[idx].used = 0;
		return -1;
	}
	queue[qtail++] = idx;
	new_list[new_count++] = idx;
	while (qhead < qtail) {
		struct dl_object *obj = &dl_objects[queue[qhead++]];
		int count = obj->needed_count;
		const char *needed[DL_NEEDED_MAX];

		for (int i = 0; i < count; i++)
			needed[i] = obj->needed[i];
		for (int i = 0; i < count; i++) {
			char dep_path[DL_NAME_MAX + 32];
			int dep_idx;

			if (make_lib_path(needed[i], dep_path,
					  sizeof(dep_path)) < 0) {
				dl_error_set("invalid dependency name %s",
					     needed[i]);
				goto fail;
			}
			dep_idx = find_existing(dep_path, needed[i]);
			if (dep_idx >= 0)
				continue;
			dep_idx = alloc_object();
			if (dep_idx < 0 || qtail >= DL_MAX) {
				dl_error_set("too many dependencies for %s", path);
				if (dep_idx >= 0)
					dl_objects[dep_idx].used = 0;
				goto fail;
			}
			strncpy(dl_objects[dep_idx].path, dep_path,
				sizeof(dl_objects[dep_idx].path) - 1);
			if (map_file(&dl_objects[dep_idx], dep_path) < 0) {
				dl_objects[dep_idx].used = 0;
				goto fail;
			}
			queue[qtail++] = dep_idx;
			new_list[new_count++] = dep_idx;
		}
	}
	*root_idx = new_list[0];
	return 0;

fail:
	unload_new_objects(new_list, new_count);
	return -1;
}
