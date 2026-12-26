/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _DL_ELF_INTERNAL_H
#define _DL_ELF_INTERNAL_H

#include <stdint.h>
#include <stddef.h>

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


extern struct dl_object dl_objects[DL_MAX];
int init_main_object(void);
int make_lib_path(const char *name, char *out, size_t cap);
void unload_new_objects(const int *new_list, int new_count);
int load_graph(const char *path, int *root_idx);

#endif
