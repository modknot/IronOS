/* SPDX-License-Identifier: GPL-2.0 */
#include <string.h>
#include <ironos/native.h>
#include <ironos/start.h>

#include "posix-tls.h"

#define TLS_MAX_MODULES 24

struct tls_module {
	uint32_t modid;
	uint32_t memsz;
	uint32_t filesz;
	uint32_t offset;
	const uint8_t *image;
};

static struct tls_module tls_modules[TLS_MAX_MODULES];
static uint32_t tls_next_modid = 1;
static uint32_t tls_used;
static uint32_t tls_lock;

static void tls_lock_acquire(void)
{
	while (__atomic_exchange_n(&tls_lock, 1, __ATOMIC_ACQUIRE))
		;
}

static void tls_lock_release(void)
{
	__atomic_store_n(&tls_lock, 0, __ATOMIC_RELEASE);
}

struct elf64_ehdr_min {
	uint8_t ident[16];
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

struct elf64_phdr_min {
	uint32_t type;
	uint32_t flags;
	uint64_t offset;
	uint64_t vaddr;
	uint64_t paddr;
	uint64_t filesz;
	uint64_t memsz;
	uint64_t align;
};

static int tls_main_ready;
static uint32_t align_up(uint32_t value, uint32_t align);

int posix_tls_register_main(void)
{
	struct elf64_ehdr_min eh;
	uint64_t base = ironos_program_base;
	uint64_t phaddr;
	uint16_t i;

	if (tls_main_ready)
		return 0;
	if (!base)
		return -1;
	memcpy(&eh, (const void *)(uintptr_t)base, sizeof(eh));
	if (eh.ident[0] != 0x7f || eh.ident[1] != 'E' || eh.ident[2] != 'L' ||
	    eh.ident[3] != 'F' || eh.phentsize != sizeof(struct elf64_phdr_min) ||
	    eh.phnum > 64 || !eh.phoff)
		return -1;
	phaddr = base + eh.phoff;
	for (i = 0; i < eh.phnum; i++) {
		struct elf64_phdr_min ph;

		memcpy(&ph, (const void *)(uintptr_t)(phaddr +
		       (uint64_t)i * sizeof(ph)), sizeof(ph));
		if (ph.type != 7 || !ph.memsz)
			continue;
		if (ph.filesz > ph.memsz || ph.memsz > POSIX_TLS_RESERVE ||
		    (ph.align && ((ph.align & (ph.align - 1)) ||
				  ph.align > 4096)))
			return -1;
		tls_lock_acquire();
		if (!tls_main_ready) {
			int slot = -1;

			for (int j = 0; j < TLS_MAX_MODULES; j++) {
				if (!tls_modules[j].modid) {
					slot = j;
					break;
				}
			}
			if (slot < 0) {
				tls_lock_release();
				return -1;
			}
			tls_modules[slot].modid = 1;
			tls_modules[slot].memsz = (uint32_t)ph.memsz;
			tls_modules[slot].filesz = (uint32_t)ph.filesz;
			tls_modules[slot].offset = (uint32_t)
				align_up((uint32_t)ph.memsz,
					 (uint32_t)(ph.align ? ph.align : 1));
			tls_modules[slot].image = (const uint8_t *)(uintptr_t)
				(base + ph.vaddr);
			tls_used = tls_modules[slot].offset;
			if (tls_next_modid < 2)
				tls_next_modid = 2;
			tls_main_ready = 1;
		}
		tls_lock_release();
		return 0;
	}
	tls_main_ready = 1;
	return 0;
}

static uint32_t align_up(uint32_t value, uint32_t align)
{
	if (align <= 1)
		return value;
	if (align > 4096)
		align = 4096;
	return (value + align - 1) & ~(align - 1);
}

int posix_tls_add_module(const void *image, size_t filesz, size_t memsz,
			 size_t align, uint32_t *modid, uint32_t *offset)
{
	struct tls_module *slot = 0;
	uint32_t new_used;

	if (!memsz || memsz > POSIX_TLS_RESERVE || filesz > memsz || !image)
		return -1;
	if (!align)
		align = 1;
	if (align > 4096)
		return -1;
	if (posix_tls_register_main() < 0)
		return -1;
	tls_lock_acquire();
	for (int i = 0; i < TLS_MAX_MODULES; i++) {
		if (!tls_modules[i].modid) {
			slot = &tls_modules[i];
			break;
		}
	}
	if (!slot) {
		tls_lock_release();
		return -1;
	}
	new_used = align_up(tls_used + (uint32_t)memsz, (uint32_t)align);
	if (new_used > POSIX_TLS_RESERVE) {
		tls_lock_release();
		return -1;
	}
	slot->modid = tls_next_modid++;
	slot->memsz = (uint32_t)memsz;
	slot->filesz = (uint32_t)filesz;
	slot->offset = new_used;
	slot->image = image;
	tls_used = new_used;
	if (modid)
		*modid = slot->modid;
	if (offset)
		*offset = slot->offset;
	tls_lock_release();
	return 0;
}

void posix_tls_remove_module(uint32_t modid)
{
	tls_lock_acquire();
	for (int i = 0; i < TLS_MAX_MODULES; i++) {
		if (tls_modules[i].modid == modid) {
			tls_modules[i].modid = 0;
			break;
		}
	}
	tls_lock_release();
}

static struct tls_module *find_module(uint32_t modid)
{
	for (int i = 0; i < TLS_MAX_MODULES; i++) {
		if (tls_modules[i].modid == modid)
			return &tls_modules[i];
	}
	return 0;
}

void posix_tls_init_module(void *tp, uint32_t modid)
{
	struct tls_module *m;

	if (!tp || !modid)
		return;
	tls_lock_acquire();
	m = find_module(modid);
	if (m) {
		uint8_t *block = (uint8_t *)tp - m->offset;

		if (m->memsz)
			memset(block, 0, m->memsz);
		if (m->filesz)
			memcpy(block, m->image, m->filesz);
	}
	tls_lock_release();
}

void posix_tls_init_thread(void *tp)
{
	if (!tp)
		return;
	(void)posix_tls_register_main();
	tls_lock_acquire();
	for (int i = 0; i < TLS_MAX_MODULES; i++) {
		struct tls_module *m = &tls_modules[i];
		uint8_t *block;

		if (!m->modid || !m->memsz)
			continue;
		block = (uint8_t *)tp - m->offset;
		memset(block, 0, m->memsz);
		if (m->filesz)
			memcpy(block, m->image, m->filesz);
	}
	tls_lock_release();
}

struct tls_index {
	uint64_t module;
	uint64_t offset;
};

void *__tls_get_addr(struct tls_index *ti)
{
	void *tp = ironos_get_fs_base();
	struct tls_module *m;

	if (!ti || !tp)
		return 0;
	(void)posix_tls_register_main();
	tls_lock_acquire();
	m = find_module((uint32_t)ti->module);
	if (!m) {
		tls_lock_release();
		return 0;
	}
	{
		uint8_t *block = (uint8_t *)tp - m->offset;
		uint64_t off = ti->offset;

		tls_lock_release();
		return block + off;
	}
}
