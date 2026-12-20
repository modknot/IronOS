/* SPDX-License-Identifier: GPL-2.0 */

#include <ironos/io/gfx.h>
#include <ironos/io/gui.h>
#include <ironos/io/net.h>
#include <ironos/io/print.h>
#include <ironos/io/types.h>

#include "gui.h"

void paint_network(const struct window *w)
{
	char buf[160];
	u8 mac[6];
	int x = w->x + gui_scale_px(16);
	int y = w->y + TITLE_H + gui_scale_px(14);

	gfx_fill(w->x + 1, w->y + TITLE_H, w->w - 2, w->h - TITLE_H - 1, COL_BODY);

	gfx_text(x, y, gui_l("Network adapter", "网络适配器"), COL_PROMPT,
		 COL_BODY);
	y += gui_scale_px(24);

	if (!net_ready()) {
		gfx_text(x, y, gui_l("No supported Ethernet controller found.",
				    "未找到受支持的以太网控制器。"),
			 COL_TEXT, COL_BODY);
		gfx_text(x, y + gui_scale_px(22),
			 gui_l("IronOS probes RTL8168 and virtio-net.",
			       "IronOS 探测 RTL8168 与 virtio-net。"),
			 COL_MUTED, COL_BODY);
		return;
	}

	snprintf(buf, sizeof(buf), "%s   %s", net_device_name(),
		 gui_l("polling mode", "轮询模式"));
	gfx_text(x, y, buf, COL_TEXT, COL_BODY);
	y += gui_scale_px(22);

	net_get_mac(mac);
	snprintf(buf, sizeof(buf), "%s      %02x:%02x:%02x:%02x:%02x:%02x",
		 gui_l("MAC address", "MAC 地址"),
		 mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
	gfx_text(x, y, buf, COL_TEXT, COL_BODY);
	y += gui_scale_px(20);

	net_format_ip(net_local_ip(), buf, sizeof(buf));
	gfx_text(x, y, gui_l("IPv4 address    ", "IPv4 地址       "),
		 COL_MUTED, COL_BODY);
	gfx_text(x + gui_scale_px(136), y, buf, COL_TEXT, COL_BODY);
	y += gui_scale_px(20);

	net_format_ip(net_netmask(), buf, sizeof(buf));
	gfx_text(x, y, gui_l("Subnet mask     ", "子网掩码        "),
		 COL_MUTED, COL_BODY);
	gfx_text(x + gui_scale_px(136), y, buf, COL_TEXT, COL_BODY);
	y += gui_scale_px(20);

	net_format_ip(net_gateway_ip(), buf, sizeof(buf));
	gfx_text(x, y, gui_l("Default gateway ", "默认网关        "),
		 COL_MUTED, COL_BODY);
	gfx_text(x + gui_scale_px(136), y, buf, COL_TEXT, COL_BODY);
	y += gui_scale_px(20);

	net_format_ip(net_dns_ip(), buf, sizeof(buf));
	gfx_text(x, y, gui_l("DNS server      ", "DNS 服务器      "),
		 COL_MUTED, COL_BODY);
	gfx_text(x + gui_scale_px(136), y, buf, COL_TEXT, COL_BODY);
	y += gui_scale_px(28);

	{
		u32 lease = net_dhcp_lease_seconds();

		snprintf(buf, sizeof(buf), "%u %s", (unsigned int)lease,
			 gui_l("seconds", "秒"));
		gfx_text(x, y, gui_l("Lease remaining ", "剩余租期       "),
			 COL_MUTED, COL_BODY);
		gfx_text(x + gui_scale_px(136), y, buf, COL_TEXT, COL_BODY);
		y += gui_scale_px(28);
	}

	gfx_hline(x, y - gui_scale_px(6), w->w - gui_scale_px(32), COL_PANEL_LINE);
	gfx_text(x, y, gui_l("Statistics", "统计"), COL_PROMPT, COL_BODY);
	y += gui_scale_px(24);

	{
		const struct net_stats *st = net_stats();

		if (st) {
			snprintf(buf, sizeof(buf),
				 gui_l("RX %llu packets / %llu bytes",
				       "接收 %llu 包 / %llu 字节"),
				 (unsigned long long)st->rx_packets,
				 (unsigned long long)st->rx_bytes);
			gfx_text(x, y, buf, COL_TEXT, COL_BODY);
			y += gui_scale_px(20);

			snprintf(buf, sizeof(buf),
				 gui_l("TX %llu packets / %llu bytes",
				       "发送 %llu 包 / %llu 字节"),
				 (unsigned long long)st->tx_packets,
				 (unsigned long long)st->tx_bytes);
			gfx_text(x, y, buf, COL_TEXT, COL_BODY);
			y += gui_scale_px(20);

			snprintf(buf, sizeof(buf),
				 gui_l("dropped %llu frames",
				       "丢弃 %llu 帧"),
				 (unsigned long long)st->rx_dropped);
			gfx_text(x, y, buf, COL_MUTED, COL_BODY);
			y += gui_scale_px(20);

			snprintf(buf, sizeof(buf),
				 gui_l("TX errors %llu",
				       "发送错误 %llu"),
				 (unsigned long long)st->tx_errors);
			gfx_text(x, y, buf, COL_MUTED, COL_BODY);
		}
	}
}
