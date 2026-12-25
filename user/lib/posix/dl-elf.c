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

#define DL_MAX 24
#define DL_SEG_MAX 8
#define DL_PHDR_MAX 16
#define DL_NEEDED_MAX 16
#define DL_NAME_MAX 160
#define DL_SPAN_MAX (512ULL << 20)

#define ELF_ET_DYN 3
#define ELF_EM_X86_64 62
#define PT_LOAD 1
#define PT_DYNAMIC 2
#define PT_TLS 7
#define PF_R 4
#define PF_W 2
#define PF_X 1
#define SHN_UNDEF 0
#define STB_LOCAL 0
#define STB_GLOBAL 1
#define STB_WEAK 2
#define STB_GNU_UNIQUE 10

#define DT_NULL 0
#define DT_NEEDED 1
#define DT_HASH 4
#define DT_STRTAB 5
#define DT_SYMTAB 6
#define DT_RELA 7
#define DT_RELASZ 8
#define DT_RELAENT 9
#define DT_STRSZ 10
#define DT_SYMENT 11
#define DT_INIT 12
#define DT_SONAME 14
#define DT_PLTRELSZ 2
#define DT_PLTREL 20
#define DT_JMPREL 23
#define DT_INIT_ARRAY 25
#define DT_INIT_ARRAYSZ 27
#define DT_GNU_HASH 0x6ffffef5

#define R_X86_64_NONE 0
#define R_X86_64_64 1
#define R_X86_64_PC32 2
#define R_X86_64_COPY 5
#define R_X86_64_GLOB_DAT 6
#define R_X86_64_JUMP_SLOT 7
#define R_X86_64_RELATIVE 8
#define R_X86_64_32 10
#define R_X86_64_32S 11
#define R_X86_64_DTPMOD64 16
#define R_X86_64_DTPOFF64 17
#define R_X86_64_TPOFF64 18
#define R_X86_64_DTPOFF32 21
#define R_X86_64_TPOFF32 23
#define R_X86_64_IRELATIVE 37

struct elf64_ehdr {
	unsigned char ident[16];
	uint16_t type;
	uint16_t machine;
	uint32_t version;
	uint64_t entry;
	uint64_t phoff;
	uint64_t shoff;
	uint32_t flags;
	uint16_t ehsize;
	uint16_t phentsize;
	uint16_t phnum;
	uint16_t shentsize;
	uint16_t shnum;
	uint16_t shstrndx;
};

struct elf64_phdr {
	uint32_t type;
	uint32_t flags;
	uint64_t offset;
	uint64_t vaddr;
	uint64_t paddr;
	uint64_t filesz;
	uint64_t memsz;
	uint64_t align;
};

struct elf64_dyn {
	int64_t tag;
	union {
		uint64_t val;
		uint64_t ptr;
	} d;
};

struct elf64_sym {
	uint32_t name;
	unsigned char info;
	unsigned char other;
	uint16_t shndx;
	uint64_t value;
	uint64_t size;
};

struct elf64_rela {
	uint64_t offset;
	uint64_t info;
	int64_t addend;
};

struct dl_segment {
	uint64_t vaddr;
	uint64_t memsz;
	uint32_t flags;
};

struct dl_object {
	int used;
	int refs;
	int is_main;
	int relocated;
	char path[192];
	char soname[DL_NAME_MAX];
	uint64_t base;
	uint64_t map_base;
	uint64_t map_span;
	int segment_count;
	struct dl_segment seg[DL_SEG_MAX];
	const char *needed[DL_NEEDED_MAX];
	int needed_count;
	const struct elf64_sym *symtab;
	const char *strtab;
	uint64_t strsz;
	uint32_t nsyms;
	const uint32_t *hash;
	const uint32_t *gnu_hash;
	const struct elf64_rela *rela;
	uint64_t rela_size;
	const struct elf64_rela *jmprel;
	uint64_t jmprel_size;
	uint64_t init_addr;
	const uint64_t *init_array;
	uint64_t init_array_count;
	const uint8_t *tls_image;
	uint64_t tls_filesz;
	uint64_t tls_memsz;
	uint64_t tls_align;
	uint32_t tls_modid;
	uint32_t tls_offset;
};

static struct dl_object dl_objects[DL_MAX];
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

static int make_lib_path(const char *name, char *out, size_t cap)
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

static int init_main_object(void)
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

static void unload_new_objects(const int *new_list, int new_count)
{
	for (int i = 0; i < new_count; i++) {
		struct dl_object *o = &dl_objects[new_list[i]];

		if (o->map_base && o->map_span)
			munmap((void *)(uintptr_t)o->map_base,
			       (size_t)o->map_span);
		memset(o, 0, sizeof(*o));
	}
}

static int load_graph(const char *path, int *root_idx)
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
