/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_VMM_H
#define _IRONOS_VMM_H

#include <kernel/types.h>

#define VMM_PRESENT 1
#define VMM_WRITE   2
#define VMM_USER    4
#define VMM_EXEC    8
#define VMM_NOACCESS 16

u64 rust_vmm_create(void);
int rust_vmm_map(u64 space, u64 virt, u64 phys, u32 flags);
int rust_vmm_map_2m(u64 space, u64 virt, u64 phys, u32 flags);
int rust_vmm_protect(u64 space, u64 virt, u32 flags);
int rust_vmm_unmap(u64 space, u64 virt);
u64 rust_vmm_translate(u64 space, u64 virt);
void rust_vmm_destroy(u64 space);
int rust_vmm_user_writable(u64 space, u64 virt);
void rust_vmm_invlpg(u64 virt);
int rust_vmm_selftest(void);

#endif /* _IRONOS_VMM_H */
