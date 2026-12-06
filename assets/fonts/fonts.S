/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Embedded TrueType subsets.  Noto Sans, Noto Sans Mono and Noto Sans SC
 * are licensed under the SIL Open Font License 1.1.  The Latin faces are
 * subsetted to U+0020..U+007E; the SC face covers GB2312 plus ASCII and
 * CJK punctuation so Chinese file names render instead of "?".
 */
	.section .rodata
	.balign 16
	.global font_noto_sans_start
font_noto_sans_start:
	.incbin "assets/fonts/notosans-regular.ttf"
	.global font_noto_sans_end
font_noto_sans_end:

	.balign 16
	.global font_noto_sans_semibold_start
font_noto_sans_semibold_start:
	.incbin "assets/fonts/notosans-semibold.ttf"
	.global font_noto_sans_semibold_end
font_noto_sans_semibold_end:

	.balign 16
	.global font_noto_sans_mono_start
font_noto_sans_mono_start:
	.incbin "assets/fonts/notosansmono-regular.ttf"
	.global font_noto_sans_mono_end
font_noto_sans_mono_end:

	.balign 16
	.global font_noto_sans_sc_start
font_noto_sans_sc_start:
	.incbin "assets/fonts/notosanssc-cn.ttf"
	.global font_noto_sans_sc_end
font_noto_sans_sc_end:
