/* SPDX-License-Identifier: GPL-2.0 */
/* Built-in initramfs payload: every user program shipped with the system. */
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

	.balign 16
	.global initramfs_edit_start
	.global initramfs_edit_end
initramfs_edit_start:
	.incbin "build/apps/edit.apc"
initramfs_edit_end:

	.balign 16
	.global initramfs_files_start
	.global initramfs_files_end
initramfs_files_start:
	.incbin "build/apps/files.apc"
initramfs_files_end:

	.balign 16
	.global initramfs_procs_start
	.global initramfs_procs_end
initramfs_procs_start:
	.incbin "build/apps/procs.apc"
initramfs_procs_end:

	.balign 16
	.global initramfs_vnc_start
	.global initramfs_vnc_end
initramfs_vnc_start:
	.incbin "build/apps/vnc.apc"
initramfs_vnc_end:
