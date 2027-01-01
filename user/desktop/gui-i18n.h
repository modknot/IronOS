/* SPDX-License-Identifier: GPL-2.0 */
#ifndef GUI_I18N_H
#define GUI_I18N_H

enum gui_lang_id {
	GUI_LANG_ZH_CN = 0,
	GUI_LANG_ZH_TW = 1,
	GUI_LANG_EN_US = 2,
	GUI_LANG_EN_GB = 3,
	GUI_LANG_JA_JP = 4,
	GUI_LANG_KO_KR = 5,
	GUI_LANG_DE_DE = 6,
	GUI_LANG_FR_FR = 7,
	GUI_LANG_ES_ES = 8,
	GUI_LANG_RU_RU = 9,
	GUI_LANG_PT_BR = 10,
	GUI_LANG_IT_IT = 11,
	GUI_LANG_NL_NL = 12,
	GUI_LANG_PL_PL = 13,
	GUI_LANG_TR_TR = 14,
	GUI_LANG_UK_UA = 15,
	GUI_LANG_SV_SE = 16,
	GUI_LANG_CS_CZ = 17,
	GUI_LANG_RO_RO = 18,
	GUI_LANG_EL_GR = 19,
	GUI_LANG_HU_HU = 20,
	GUI_LANG_ID_ID = 21,
	GUI_LANG_VI_VN = 22,
	GUI_LANG_ZH_HK = 23,
	GUI_LANG_COUNT = 24
};

struct gui_i18n_entry {
	const char *key;
	const char *text;
};

#define GUI_I18N_DECLARE(sym)						\
	extern const struct gui_i18n_entry gui_i18n_##sym[];		\
	extern const int gui_i18n_##sym##_count

GUI_I18N_DECLARE(zh_tw);
GUI_I18N_DECLARE(ja);
GUI_I18N_DECLARE(ko);
GUI_I18N_DECLARE(de);
GUI_I18N_DECLARE(fr);
GUI_I18N_DECLARE(es);
GUI_I18N_DECLARE(ru);
GUI_I18N_DECLARE(pt);
GUI_I18N_DECLARE(it);

/* Returns the translated string, or 0 when the language has no pack entry. */
const char *gui_i18n_lookup(int language_id, const char *en);

#endif
