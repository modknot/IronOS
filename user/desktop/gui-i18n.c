/* SPDX-License-Identifier: GPL-2.0 */
#include <ironos/io/string.h>
#include <ironos/io/types.h>

#include "gui-i18n.h"

struct gui_i18n_pack {
	int lang_id;
	const struct gui_i18n_entry *entries;
	const int *count;
};

static const struct gui_i18n_pack packs[] = {
	{ GUI_LANG_ZH_TW, gui_i18n_zh_tw, &gui_i18n_zh_tw_count },
	{ GUI_LANG_ZH_HK, gui_i18n_zh_tw, &gui_i18n_zh_tw_count },
	{ GUI_LANG_JA_JP, gui_i18n_ja, &gui_i18n_ja_count },
	{ GUI_LANG_KO_KR, gui_i18n_ko, &gui_i18n_ko_count },
	{ GUI_LANG_DE_DE, gui_i18n_de, &gui_i18n_de_count },
	{ GUI_LANG_FR_FR, gui_i18n_fr, &gui_i18n_fr_count },
	{ GUI_LANG_ES_ES, gui_i18n_es, &gui_i18n_es_count },
	{ GUI_LANG_RU_RU, gui_i18n_ru, &gui_i18n_ru_count },
	{ GUI_LANG_PT_BR, gui_i18n_pt, &gui_i18n_pt_count },
	{ GUI_LANG_IT_IT, gui_i18n_it, &gui_i18n_it_count },
};

const char *gui_i18n_lookup(int language_id, const char *en)
{
	const struct gui_i18n_entry *tab = 0;
	int lo = 0, hi = -1;

	if (!en)
		return 0;
	for (unsigned int i = 0; i < sizeof(packs) / sizeof(packs[0]); i++) {
		if (packs[i].lang_id == language_id) {
			tab = packs[i].entries;
			hi = *packs[i].count - 1;
			break;
		}
	}
	if (!tab)
		return 0;
	while (lo <= hi) {
		int mid = lo + (hi - lo) / 2;
		int c = strcmp(en, tab[mid].key);

		if (!c)
			return tab[mid].text;
		if (c < 0)
			hi = mid - 1;
		else
			lo = mid + 1;
	}
	return 0;
}
