// SPDX-License-Identifier: GPL-2.0
#include <ironos/io/gui.h>
#include <ironos/io/locale.h>
#include <ironos/io/net.h>
#include <ironos/io/string.h>
#include <ironos/io/time.h>
#include <ironos/io/types.h>
#include <ironos/io/print.h>

#include "gui-settings.h"

static const char *const ntp_hosts[] = {
	"pool.ntp.org", "ntp.aliyun.com", "time.cloudflare.com", "time.windows.com"
};

void settings_sync_ntp(void)
{
	struct iron_settings *s = gui_cfg();
	int zh = gui_language_zh();
	const char *ok = 0;
	char msg[96];

	if (!net_ready()) {
		settings_notify(zh ? "同步失败：网络未连接" : "Sync failed: network unavailable");
		return;
	}
	settings_notify(zh ? "正在同步时间..." : "Synchronizing clock...");
	for (int i = 0; i < (int)(sizeof(ntp_hosts) / sizeof(ntp_hosts[0])) && !ok; i++) {
		unsigned int ip = 0;
		char ipstr[32], out[64];

		if (io_net_dns(ntp_hosts[i], &ip) < 0)
			continue;
		snprintf(ipstr, sizeof(ipstr), "%u.%u.%u.%u",
			 ip & 0xff, (ip >> 8) & 0xff, (ip >> 16) & 0xff,
			 (ip >> 24) & 0xff);
		out[0] = '\0';
		if (io_net_cmd(IO_NET_NTP, ipstr, out, sizeof(out) - 1) >= 0)
			ok = ntp_hosts[i];
	}
	if (!ok) {
		settings_notify(zh ? "同步失败：时间服务器无响应" :
				"Sync failed: time server did not respond");
		return;
	}
	s->last_sync_unix = (u32)io_time_unix();
	gui_settings_commit();
	snprintf(msg, sizeof(msg), zh ? "时钟已与 %s 同步" :
		 "Clock synchronized with %s", ok);
	settings_notify(msg);
}
