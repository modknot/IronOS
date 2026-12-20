/* SPDX-License-Identifier: GPL-2.0 */

#include <ironos/io/storage.h>
#include <ironos/io/gfx.h>
#include <ironos/io/gui.h>
#include <ironos/io/memory.h>
#include <ironos/io/net.h>
#include <ironos/io/storage.h>
#include <ironos/io/print.h>
#include <ironos/io/string.h>
#include <ironos/io/time.h>
#include <ironos/io/types.h>
#include <ironos/io/usb.h>
#include <ironos/version.h>

#include "gui.h"

void paint_sysinfo(const struct window *w)
{
	char buf[160];
	int x = w->x + gui_scale_px(14);
	int y = w->y + TITLE_H + gui_scale_px(12);

	gfx_fill(w->x + 1, w->y + TITLE_H, w->w - 2,
		 w->h - TITLE_H - 1, COL_BODY);

	snprintf(buf, sizeof(buf), "IronOS " IRONOS_VERSION "   x86_64   LP64");
	gfx_text(x, y, buf, COL_TEXT, COL_BODY);

	snprintf(buf, sizeof(buf), gui_l("Memory: %llu MiB free of %llu MiB",
				 "内存：%llu MiB 可用 / 共 %llu MiB"),
		 (unsigned long long)(io_memory_free() >> 20),
		 (unsigned long long)(io_memory_total() >> 20));
	gfx_text(x, y + gui_scale_px(24), buf, COL_TEXT, COL_BODY);

	snprintf(buf, sizeof(buf), gui_l("Pages:  %llu free / %llu",
				 "页：%llu 空闲 / %llu"),
		 (unsigned long long)io_pages_free_count(),
		 (unsigned long long)io_pages_total());
	gfx_text(x, y + gui_scale_px(44), buf, COL_TEXT, COL_BODY);

	snprintf(buf, sizeof(buf), gui_l("Video:  %ux%u, %d%% UI, %s buffer",
				 "显示：%ux%u，%d%% 界面，%s缓冲"),
		 (unsigned int)gfx_width(), (unsigned int)gfx_height(),
		 gfx_ui_scale(), gfx_backed() ? gui_l("back", "后备") :
					       gui_l("direct", "直接"));
	gfx_text(x, y + gui_scale_px(64), buf, COL_TEXT, COL_BODY);

	snprintf(buf, sizeof(buf), gui_l("Input:  keyboard %s, gui %s",
				 "输入：键盘 %s，鼠标 %s"),
		 xhci_keyboard_ready() ? "USB" : "PS/2",
		 gui_mouse_ready() ? gui_l("ready", "就绪") :
				    gui_l("keys", "按键"));
	gfx_text(x, y + gui_scale_px(84), buf, COL_TEXT, COL_BODY);

	{
		u32 up = (u32)io_uptime_seconds();

		snprintf(buf, sizeof(buf), gui_l("Uptime: %02u:%02u:%02u",
					 "运行时间：%02u:%02u:%02u"),
			 up / 3600, (up / 60) % 60, up % 60);
		gfx_text(x, y + gui_scale_px(104), buf, COL_MUTED, COL_BODY);
	}

	snprintf(buf, sizeof(buf), "%s", gui_l("Filesystem: ramfs",
					       "文件系统：ramfs"));
	if (fat32_ready())
		snprintf(buf + strlen(buf), sizeof(buf) - strlen(buf),
			 ", FAT32 /disk");
	if (ntfs_mount_count()) {
		snprintf(buf + strlen(buf), sizeof(buf) - strlen(buf),
			 ", NTFS");
		for (int i = 0; i < ntfs_mount_count(); i++) {
			const struct io_ntfs_mount_info *m = ntfs_mount_get(i);

			if (m)
				snprintf(buf + strlen(buf),
					 sizeof(buf) - strlen(buf),
					 " /%s", m->name);
		}
	}
	gfx_text(x, y + gui_scale_px(140), buf, COL_MUTED, COL_BODY);

	if (net_ready()) {
		u32 ip = net_local_ip();

		snprintf(buf, sizeof(buf),
			 gui_l("Network: %s %u.%u.%u.%u",
			       "网络：%s %u.%u.%u.%u"), net_device_name(),
			 (unsigned int)(ip & 0xff),
			 (unsigned int)((ip >> 8) & 0xff),
			 (unsigned int)((ip >> 16) & 0xff),
			 (unsigned int)((ip >> 24) & 0xff));
		gfx_text(x, y + gui_scale_px(122), buf, COL_MUTED, COL_BODY);
	} else {
		gfx_text(x, y + gui_scale_px(122),
			 gui_l("Network: no device", "网络：无设备"),
			 COL_MUTED, COL_BODY);
	}

	gfx_text(x, y + gui_scale_px(160),
		 gui_l("Heap: Rust slab allocator", "堆：Rust slab 分配器"),
		 COL_MUTED, COL_BODY);
}
