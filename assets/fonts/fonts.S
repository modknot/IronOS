/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Embedded TrueType subsets.  Noto Sans, Noto Sans Mono, Noto Sans SC and
 * Noto Sans KR are licensed under the SIL Open Font License 1.1.  The Latin
 * faces are subsetted to U+0020..U+007E; the SC face covers GB2312, Big5,
 * kana, Greek, Cyrillic, Latin Extended and CJK punctuation; the KR face
 * covers modern Hangul syllables.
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

	.balign 16
	.global font_noto_sans_kr_start
font_noto_sans_kr_start:
	.incbin "assets/fonts/notosanskr-cn.ttf"
	.global font_noto_sans_kr_end
font_noto_sans_kr_end:
