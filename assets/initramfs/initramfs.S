/* SPDX-License-Identifier: GPL-2.0 */
/* Built-in initramfs payload: init, shell and desktop user programs. */
	.section .rodata
	.balign 16
	.global initramfs_init_start
	.global initramfs_init_end
initramfs_init_start:
	.incbin "build/apps/init.apc"
initramfs_init_end:

	.balign 16
	.global initramfs_sh_start
	.global initramfs_sh_end
initramfs_sh_start:
	.incbin "build/apps/sh.apc"
initramfs_sh_end:

	.balign 16
	.global initramfs_desktop_start
	.global initramfs_desktop_end
initramfs_desktop_start:
	.incbin "build/apps/desktop.apc"
initramfs_desktop_end:
