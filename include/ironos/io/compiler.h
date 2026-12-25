/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_IO_COMPILER_H
#define _IRONOS_IO_COMPILER_H

#ifdef __cplusplus
extern "C" {
#endif

#define __section(name) __attribute__((__section__(name)))
#define __aligned(x) __attribute__((__aligned__(x)))
#define __packed __attribute__((__packed__))
#define __used __attribute__((__used__))
#define __unused __attribute__((__unused__))
#define __weak __attribute__((__weak__))
#define __noreturn __attribute__((__noreturn__))
#define __always_inline inline __attribute__((__always_inline__))
#define __noinline __attribute__((__noinline__))
#define __printf(fmt, args) __attribute__((__format__(__printf__, fmt, args)))
#define __visible __attribute__((__externally_visible__))
#define __cold __attribute__((__cold__))

#define __init __section(".init.text")
#define __initdata __section(".init.data")
#define __initconst __section(".init.rodata")
#define __exit __section(".exit.text")

#define likely(x) __builtin_expect(!!(x), 1)
#define unlikely(x) __builtin_expect(!!(x), 0)

#define barrier() asm volatile("" ::: "memory")

#ifndef offsetof
#define offsetof(type, member) __builtin_offsetof(type, member)
#endif

#define container_of(ptr, type, member) \
	((type *)((char *)(ptr) - offsetof(type, member)))

#define READ_ONCE(x) (*(volatile typeof(x) *)(&(x)))
#define WRITE_ONCE(x, v) (*(volatile typeof(x) *)(&(x)) = (v))

#ifdef __cplusplus
}
#endif

#endif /* _IRONOS_IO_COMPILER_H */
