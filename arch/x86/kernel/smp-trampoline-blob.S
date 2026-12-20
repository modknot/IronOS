/* SPDX-License-Identifier: GPL-2.0 */
	.section .rodata
	.globl smp_trampoline_blob_start
	.globl smp_trampoline_blob_end
	.balign 16
smp_trampoline_blob_start:
	.incbin "build/uefi/smp-trampoline.bin"
smp_trampoline_blob_end:
