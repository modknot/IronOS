/* SPDX-License-Identifier: GPL-2.0 */
#include <ironos/io/gui.h>
#include <ironos/io/locale.h>
#include <ironos/io/locale-data.h>
#include <ironos/io/net.h>
#include <ironos/io/print.h>
#include <ironos/io/string.h>
#include <ironos/io/types.h>

#include "gui-i18n.h"
#include "gui-settings.h"

static int http_get(const char *host, const char *path, char *body,
		    size_t body_size)
{
	unsigned int ip = 0;
	char ipstr[24];
	char req[256];
	char cmd[340];
	char out[720];
	const char *p;
	const char *sep;
	long ret;

	if (io_net_dns(host, &ip) < 0)
		return -1;
	snprintf(ipstr, sizeof(ipstr), "%u.%u.%u.%u",
		 ip & 0xff, (ip >> 8) & 0xff, (ip >> 16) & 0xff,
		 (ip >> 24) & 0xff);
	snprintf(req, sizeof(req),
		 "GET %s HTTP/1.0\r\nHost: %s\r\nUser-Agent: IronOS\r\nConnection: close\r\n\r\n",
		 path, host);
	snprintf(cmd, sizeof(cmd), "%s 80 %s", ipstr, req);
	out[0] = '\0';
	ret = io_net_cmd(IO_NET_TCP, cmd, out, sizeof(out) - 1);
	if (ret < 0)
		return -1;
	out[sizeof(out) - 1] = '\0';
	p = strstr(out, "received: ");
	if (!p)
		return -1;
	p += 10;
	sep = strstr(p, "\r\n\r\n");
	if (sep)
		p = sep + 4;
	snprintf(body, body_size, "%s", p);
	return 0;
}

static int parse_json_country(const char *body, char code[3])
{
	const char *p = strstr(body, "\"countryCode\"");
	int i;

	if (!p)
		return -1;
	p = strchr(p, ':');
	if (!p)
		return -1;
	p = strchr(p + 1, '"');
	if (!p || p[1] < 'A' || p[1] > 'Z' || p[2] < 'A' || p[2] > 'Z')
		return -1;
	code[0] = p[1];
	code[1] = p[2];
	code[2] = '\0';
	for (i = 0; i < 2; i++)
		if (code[i] < 'A' || code[i] > 'Z')
			return -1;
	return 0;
}

static int parse_ip2c_country(const char *body, char code[3])
{
	const char *p = strchr(body, ';');

	if (!p || p[1] < 'A' || p[1] > 'Z' || p[2] < 'A' || p[2] > 'Z')
		return -1;
	code[0] = p[1];
	code[1] = p[2];
	code[2] = '\0';
	return 0;
}

static int detect_country(char code[3])
{
	char body[640];

	if (http_get("ip-api.com", "/json/?fields=countryCode", body,
		     sizeof(body)) == 0 && parse_json_country(body, code) == 0)
		return 0;
	if (http_get("ip2c.org", "/self", body, sizeof(body)) == 0 &&
	    parse_ip2c_country(body, code) == 0)
		return 0;
	return -1;
}

struct lang_country {
	const char *cc;
	u8 lang;
};

static const struct lang_country lang_country_map[] = {
	{ "CN", GUI_LANG_ZH_CN }, { "SG", GUI_LANG_ZH_CN },
	{ "TW", GUI_LANG_ZH_TW }, { "HK", GUI_LANG_ZH_TW },
	{ "MO", GUI_LANG_ZH_TW },
	{ "GB", GUI_LANG_EN_GB }, { "IE", GUI_LANG_EN_GB },
	{ "US", GUI_LANG_EN_US }, { "CA", GUI_LANG_EN_US },
	{ "AU", GUI_LANG_EN_US }, { "NZ", GUI_LANG_EN_US },
	{ "IN", GUI_LANG_EN_US }, { "ZA", GUI_LANG_EN_US },
	{ "PH", GUI_LANG_EN_US },
	{ "JP", GUI_LANG_JA_JP },
	{ "KR", GUI_LANG_KO_KR },
	{ "DE", GUI_LANG_DE_DE }, { "AT", GUI_LANG_DE_DE },
	{ "CH", GUI_LANG_DE_DE }, { "LI", GUI_LANG_DE_DE },
	{ "FR", GUI_LANG_FR_FR }, { "BE", GUI_LANG_FR_FR },
	{ "MC", GUI_LANG_FR_FR }, { "LU", GUI_LANG_FR_FR },
	{ "ES", GUI_LANG_ES_ES }, { "MX", GUI_LANG_ES_ES },
	{ "AR", GUI_LANG_ES_ES }, { "CO", GUI_LANG_ES_ES },
	{ "CL", GUI_LANG_ES_ES }, { "PE", GUI_LANG_ES_ES },
	{ "VE", GUI_LANG_ES_ES }, { "EC", GUI_LANG_ES_ES },
	{ "GT", GUI_LANG_ES_ES }, { "CU", GUI_LANG_ES_ES },
	{ "BO", GUI_LANG_ES_ES }, { "DO", GUI_LANG_ES_ES },
	{ "HN", GUI_LANG_ES_ES }, { "PY", GUI_LANG_ES_ES },
	{ "SV", GUI_LANG_ES_ES }, { "NI", GUI_LANG_ES_ES },
	{ "CR", GUI_LANG_ES_ES }, { "PA", GUI_LANG_ES_ES },
	{ "UY", GUI_LANG_ES_ES }, { "PR", GUI_LANG_ES_ES },
	{ "RU", GUI_LANG_RU_RU }, { "BY", GUI_LANG_RU_RU },
	{ "KZ", GUI_LANG_RU_RU }, { "KG", GUI_LANG_RU_RU },
	{ "BR", GUI_LANG_PT_BR }, { "PT", GUI_LANG_PT_BR },
	{ "IT", GUI_LANG_IT_IT },
};

static int lang_from_country(const char *code)
{
	for (unsigned int i = 0; i < sizeof(lang_country_map) / sizeof(lang_country_map[0]); i++) {
		if (strcmp(lang_country_map[i].cc, code) == 0)
			return lang_country_map[i].lang;
	}
	return GUI_LANG_EN_US;
}

void gui_detect_initial_locale(void)
{
	struct iron_settings *s = gui_cfg();
	char code[3];
	char note[128];
	int ri = -1;
	int detected = 0;

	if (!gui_login_needs_setup())
		return;
	if (detect_country(code) == 0) {
		ri = io_locale_find_region_code(code);
		if (ri >= 0) {
			detected = 1;
			s->language_index = (u8)lang_from_country(code);
			s->region_index = (u16)ri;
			s->timezone_index = (u16)io_locale_region_tz(ri);
			s->auto_timezone = 1;
			s->preferred_lang_count = 1;
			s->preferred_langs[0] = s->language_index;
			settings_region_apply_recommended(s, ri);
			gui_settings_commit();
		}
	}
	if (detected && ri >= 0) {
		const struct io_region *r = io_locale_region_at(ri);
		const char *rname = gui_language_zh() ? r->name_zh : r->name_en;

		snprintf(note, sizeof(note), "%s: %s (%s) · %s: %s",
			 gui_l("Location", "位置"), rname, r->code,
			 gui_l("Language", "语言"),
			 settings_lang_native(s->language_index));
		io_print("first boot: locale from network %s -> region %s lang %u\n",
			 code, r->code, s->language_index);
	} else {
		snprintf(note, sizeof(note), "%s", gui_l("Location unavailable · Default: China (CN) · Chinese", "未检测到网络位置 · 使用默认：中国 (CN) · 简体中文"));
		io_print("first boot: locale detection failed, using defaults\n");
	}
	gui_lock_set_locale_notice(note);
}
