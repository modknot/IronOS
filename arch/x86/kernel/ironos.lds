/* SPDX-License-Identifier: GPL-2.0 */
OUTPUT_FORMAT("elf64-x86-64")
OUTPUT_ARCH(i386:x86-64)
ENTRY(_start)

SECTIONS
{
	. = 0x100000;

	__kernel_start = .;

	.multiboot : {
		KEEP(*(.multiboot))
	}

	.text : ALIGN(4096) {
		*(.text.boot)
		*(.text .text.*)
	}

	.rodata : ALIGN(4096) {
		*(.rodata .rodata.*)
	}

	.data : ALIGN(4096) {
		*(.data .data.*)
	}

	.bss : ALIGN(4096) {
		__bss_start = .;
		*(.bss .bss.*)
		*(COMMON)
		__bss_end = .;
	}

	__kernel_end = .;

	/DISCARD/ : {
		*(.eh_frame .eh_frame.*)
		*(.comment .comment.*)
		*(.note .note.*)
	}
}
