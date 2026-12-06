/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_TYPES_H
#define _IRONOS_TYPES_H

#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef uint8_t  u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;

typedef int8_t  s8;
typedef int16_t s16;
typedef int32_t s32;
typedef int64_t s64;

typedef u64 phys_addr_t;
typedef u64 dma_addr_t;
typedef u64 pfn_t;
typedef u64 uptr_t;

#ifndef _IRONOS_SSIZE_T
#define _IRONOS_SSIZE_T
typedef int64_t ssize_t;
#endif

typedef u32 gfp_t;

#ifndef NULL
#define NULL ((void *)0)
#endif

#define MIN(a, b) ((a) < (b) ? (a) : (b))
#define MAX(a, b) ((a) > (b) ? (a) : (b))
#define CLAMP(v, lo, hi) MIN(MAX(v, lo), hi)
#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))
#define ALIGN(x, a) (((x) + (a) - 1) & ~((a) - 1))
#define IS_ALIGNED(x, a) (((x) & ((a) - 1)) == 0)
#define DIV_ROUND_UP(n, d) (((n) + (d) - 1) / (d))
#define BITS_PER_LONG 64
#define BIT(nr) (1ULL << (nr))

#endif /* _IRONOS_TYPES_H */
