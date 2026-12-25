/* SPDX-License-Identifier: GPL-2.0 */
#include "posix-internal.h"
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>

#define HEAP_CHUNK (256UL * 1024)
#define ALIGN_UP(x, a) (((x) + ((a) - 1)) & ~((size_t)(a) - 1))

struct mem_block {
	size_t size;
	struct mem_block *next;
	int free;
	int pad;
};

struct mem_hdr {
	struct mem_block *block;
	size_t req;
};

static struct mem_block *blocks;
static volatile int heap_lock;

static void heap_acquire(void)
{
	while (__atomic_exchange_n(&heap_lock, 1, __ATOMIC_ACQUIRE))
		__asm__ volatile("pause");
}

static void heap_release(void)
{
	__atomic_store_n(&heap_lock, 0, __ATOMIC_RELEASE);
}

static struct mem_block *heap_extend(size_t need)
{
	struct mem_block *b;
	size_t total = ALIGN_UP(need + sizeof(*b) + sizeof(struct mem_hdr),
				HEAP_CHUNK);
	void *p = ironos_mmap(0, total, IRONOS_PROT_READ |
			      IRONOS_PROT_WRITE,
			      IRONOS_MAP_ANONYMOUS | IRONOS_MAP_PRIVATE);

	if (!p)
		return 0;
	b = p;
	b->size = total - sizeof(*b);
	b->free = 1;
	b->next = blocks;
	blocks = b;
	return b;
}

static void *heap_alloc(size_t size, size_t align)
{
	struct mem_block *b;
	struct mem_hdr *hdr;
	void *raw;
	uintptr_t user;

	if (!size)
		size = 1;
	if (align < 16)
		align = 16;
	if ((align & (align - 1)) || size > (~(size_t)0) - align - 64) {
		errno = EINVAL;
		return 0;
	}
	heap_acquire();
	for (b = blocks; b; b = b->next) {
		size_t need = ALIGN_UP(size + sizeof(struct mem_hdr) + align,
				       64);

		if (!b->free || b->size < need)
			continue;
		if (b->size >= need + sizeof(struct mem_block) + 64) {
			struct mem_block *rest =
				(struct mem_block *)((char *)(b + 1) + need);

			rest->size = b->size - need - sizeof(*rest);
			rest->free = 1;
			rest->next = b->next;
			b->size = need;
			b->next = rest;
		}
		b->free = 0;
		raw = (char *)(b + 1) + sizeof(struct mem_hdr);
		user = ALIGN_UP((uintptr_t)raw, align);
		hdr = (struct mem_hdr *)(user - sizeof(*hdr));
		hdr->block = b;
		hdr->req = size;
		heap_release();
		return (void *)user;
	}
	b = heap_extend(size + align);
	if (!b) {
		heap_release();
		errno = ENOMEM;
		return 0;
	}
	heap_release();
	return heap_alloc(size, align);
}

void *malloc(size_t size)
{
	return heap_alloc(size, 16);
}

void *calloc(size_t count, size_t size)
{
	void *p;

	if (count && size > (~(size_t)0) / count) {
		errno = ENOMEM;
		return 0;
	}
	p = heap_alloc(count * size, 16);
	if (p)
		memset(p, 0, count * size);
	return p;
}

void free(void *ptr)
{
	struct mem_hdr *hdr;
	struct mem_block *b;

	if (!ptr)
		return;
	hdr = (struct mem_hdr *)((char *)ptr - sizeof(*hdr));
	b = hdr->block;
	heap_acquire();
	b->free = 1;
	for (b = blocks; b && b->next;) {
		if (b->free && b->next->free &&
		    (char *)(b + 1) + b->size == (char *)b->next) {
			b->size += sizeof(struct mem_block) + b->next->size;
			b->next = b->next->next;
		} else {
			b = b->next;
		}
	}
	heap_release();
}

void *realloc(void *ptr, size_t size)
{
	struct mem_hdr *hdr;
	void *fresh;
	size_t old;

	if (!ptr)
		return malloc(size);
	if (!size) {
		free(ptr);
		return 0;
	}
	hdr = (struct mem_hdr *)((char *)ptr - sizeof(*hdr));
	old = hdr->req;
	fresh = malloc(size);
	if (!fresh)
		return 0;
	memcpy(fresh, ptr, old < size ? old : size);
	free(ptr);
	return fresh;
}

int posix_memalign(void **out, size_t alignment, size_t size)
{
	void *p;

	if (alignment < sizeof(void *) || (alignment & (alignment - 1)))
		return EINVAL;
	p = heap_alloc(size, alignment);
	if (!p)
		return ENOMEM;
	*out = p;
	return 0;
}

void *aligned_alloc(size_t alignment, size_t size)
{
	void *p = 0;

	if (alignment < sizeof(void *) || (alignment & (alignment - 1)) ||
	    (size % alignment))
		return 0;
	if (posix_memalign(&p, alignment, size) != 0)
		return 0;
	return p;
}

void abort(void)
{
	(void)ironos_write("Aborted\n", 8);
	ironos_exit_code(134);
}

void exit(int status)
{
	ironos_exit_code(status);
}
