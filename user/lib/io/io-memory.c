/* SPDX-License-Identifier: GPL-2.0 */
#include <ironos/native.h>
#include <ironos/io/io.h>

/* ---- memory ---- */
static u64 arena_next;
static u64 arena_end;

void *io_mem_alloc(size_t size)
{
	u64 p;
	size_t chunk;

	if (!size)
		size = 1;
	p = (arena_next + 15) & ~15ULL;
	if (p + size + 16 > arena_end) {
		chunk = size + 16 + 65535;
		chunk &= ~(size_t)4095;
		if (chunk < 65536)
			chunk = 65536;
		arena_next = (u64)(uintptr_t)ironos_mem_alloc(chunk);
		if (!arena_next)
			return NULL;
		p = arena_next;
		arena_end = p + chunk;
	}
	arena_next = p + 16 + size;
	*(size_t *)(uintptr_t)p = size;
	return (void *)(uintptr_t)(p + 16);
}

void *io_mem_zalloc(size_t size)
{
	void *p = io_mem_alloc(size);

	if (p)
		memset(p, 0, size);
	return p;
}

void *io_mem_realloc(void *ptr, size_t size)
{
	void *fresh;
	size_t old = 0;

	if (!ptr)
		return io_mem_alloc(size);
	if (!size)
		return NULL;
	old = *(size_t *)((char *)ptr - 16);
	fresh = io_mem_alloc(size);
	if (!fresh)
		return NULL;
	memcpy(fresh, ptr, old < size ? old : size);
	return fresh;
}

void io_mem_free(const void *ptr)
{
	(void)ptr;
}

u64 io_pages_alloc(u32 count)
{
	u64 size = (u64)count * IO_PAGE_SIZE;
	void *p = ironos_mem_alloc((size_t)size);

	if (!p)
		return 0;
	memset(p, 0, (size_t)size);
	return (u64)(uintptr_t)p;
}

void io_pages_free(u64 addr, u32 count)
{
	(void)addr;
	(void)count;
}


void *io_mmap(void *addr, size_t length, int prot, int flags)
{
	return ironos_mmap(addr, length, prot, flags);
}

void *io_mmap_file(long handle, size_t length, int prot)
{
	return ironos_mmap_file(handle, length, prot);
}

long io_msync_file(long handle, const void *addr, size_t length,
		   size_t offset)
{
	return ironos_msync_file(handle, addr, length, offset);
}

long io_mprotect(void *addr, size_t length, int prot)
{
	return ironos_mprotect(addr, length, prot);
}

long io_munmap(void *addr, size_t length)
{
	return ironos_munmap(addr, length);
}

long io_futex(void *addr, int op, unsigned int value,
	      unsigned long timeout_ms)
{
	return ironos_futex(addr, op, value, timeout_ms);
}

long io_set_fs_base(void *base)
{
	return ironos_set_fs_base(base);
}

void *io_get_fs_base(void)
{
	return ironos_get_fs_base();
}

long io_shm_open(unsigned int key, size_t pages)
{
	return ironos_shm_open(key, pages);
}

void *io_shm_map(long id, int prot)
{
	return ironos_shm_map(id, prot);
}
