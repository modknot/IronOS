/* SPDX-License-Identifier: GPL-2.0 */
#include <ironos/io/gui.h>
#include <ironos/io/locale.h>
#include <ironos/io/locale-data.h>
#include <ironos/io/net.h>
#include <ironos/io/print.h>
#include <ironos/io/string.h>
#include <ironos/io/types.h>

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

void gui_detect_initial_locale(void)
{
	struct iron_settings *s = gui_cfg();
	char code[3];
	char note[128];
	int ri = -1;
	int zh;
	int detected = 0;

	if (!gui_login_needs_setup())
		return;
	if (detect_country(code) == 0) {
		ri = io_locale_find_region_code(code);
		if (ri >= 0) {
			detected = 1;
			zh = !strcmp(code, "CN") || !strcmp(code, "TW") ||
			     !strcmp(code, "HK") || !strcmp(code, "MO");
			s->language_index = (u8)(zh ? 0 : 2);
			s->region_index = (u16)ri;
			s->timezone_index = (u16)io_locale_region_tz(ri);
			s->auto_timezone = 1;
			s->preferred_lang_count = 1;
			s->preferred_langs[0] = s->language_index;
			settings_region_apply_recommended(s, ri);
			gui_settings_commit();
		}
	}
	zh = s->language_index == 0;
	if (detected && ri >= 0) {
		const struct io_region *r = io_locale_region_at(ri);

		snprintf(note, sizeof(note), zh ?
			 "所在位置：%s (%s) · 初始语言：简体中文" :
			 "Location: %s (%s) · Language: English",
			 zh ? r->name_zh : r->name_en, r->code);
		io_print("first boot: locale from network %s -> region %s lang %u\n",
			 code, r->code, s->language_index);
	} else {
		snprintf(note, sizeof(note), zh ?
			 "未检测到网络位置 · 使用默认：中国 (CN) · 简体中文" :
			 "Location unavailable · Default: China (CN) · Chinese");
		io_print("first boot: locale detection failed, using defaults\n");
	}
	gui_lock_set_locale_notice(note);
}
