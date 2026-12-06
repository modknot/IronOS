/* SPDX-License-Identifier: GPL-2.0 */
	.section .rodata
	.global setup_kernel_start
	.global setup_kernel_end
	.global setup_bootmgr_start
	.global setup_bootmgr_end
	.balign 16
setup_kernel_start:
	.incbin "build/uefi/BOOTX64.EFI"
setup_kernel_end:
	.balign 16
setup_bootmgr_start:
	.incbin "build/uefi/BOOTMGR.EFI"
setup_bootmgr_end:
