/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _ELF_INTERNAL_H
#define _ELF_INTERNAL_H

#include <kernel/types.h>
#include <kernel/fs.h>
#include <kernel/mm.h>
#include <kernel/proc.h>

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

void exec_image_release(struct task *task);
int image_page_index(const struct exec_image *image, u64 virt);
int image_map_page(struct exec_image *image, u64 virt, u32 flags);
int image_copy_to(struct exec_image *image, u64 virt, const void *src, u64 len);
int image_copy_from(struct exec_image *image, void *dst, u64 virt, u64 len);
int image_read_u32(struct exec_image *image, u64 virt, u32 *out);
int object_string(struct exec_image *image, const struct elf_object *object, u32 offset, char *out, size_t size);
int object_has_load_range(const struct elf_object *object, u64 start, u64 size, u32 required_flags);
int read_file(const char *path, int require_exec, struct inode **inode_out, u64 *size);
int map_object(struct exec_image *image, struct elf_object *object, u32 slot);

#endif
