// SPDX-License-Identifier: GPL-2.0
#include <ironos/io/fs.h>
#include <ironos/io/gfx.h>
#include <ironos/io/gui.h>
#include <ironos/io/locale.h>
#include <ironos/io/locale-data.h>
#include <ironos/io/memory.h>
#include <ironos/io/net.h>
#include <ironos/io/storage.h>
#include <ironos/io/string.h>
#include <ironos/io/time.h>
#include <ironos/io/types.h>
#include <ironos/version.h>
#include <ironos/io/print.h>

#include "gui-settings.h"

struct sys_menu_item {
	int page;
	const char *en;
	const char *zh;
	const char *desc_en;
	const char *desc_zh;
};

static const struct sys_menu_item sys_items[] = {
	{ PAGE_SYSTEM_NOTIFICATIONS, "Notifications & actions", "通知和操作",
	  "Banners, action center, lock screen", "横幅、操作中心、锁屏" },
	{ PAGE_SYSTEM_FOCUS, "Focus assist", "专注助手",
	  "Automatic rules and priority list", "自动规则与优先级列表" },
	{ PAGE_SYSTEM_POWER, "Power & sleep", "电源和睡眠",
	  "Screen and sleep timeouts", "屏幕与睡眠超时" },
	{ PAGE_SYSTEM_STORAGE, "Storage", "存储",
	  "Disk usage and Storage Sense", "磁盘使用与存储感知" },
	{ PAGE_SYSTEM_TABLET, "Tablet mode", "平板电脑",
	  "Touch layout and taskbar options", "触控布局与任务栏选项" },
	{ PAGE_SYSTEM_MULTITASK, "Multitasking", "多任务处理",
	  "Snap windows and virtual desktops", "贴靠窗口与虚拟桌面" },
	{ PAGE_SYSTEM_PROJECT, "Projecting to this PC", "投影到此电脑",
	  "Permissions and pairing", "权限与配对" },
	{ PAGE_SYSTEM_SHARED, "Shared experiences", "体验共享",
	  "Nearby sharing and sync", "就近共享与同步" },
	{ PAGE_SYSTEM_COMPONENTS, "System components", "系统组件",
	  "Running services and drivers", "正在运行的服务与驱动" },
	{ PAGE_SYSTEM_CLIPBOARD, "Clipboard", "剪贴板",
	  "History and cross-device sync", "历史记录与跨设备同步" },
	{ PAGE_SYSTEM_REMOTE, "Remote Desktop", "远程桌面",
	  "Remote connection preferences", "远程连接首选项" },
	{ PAGE_SYSTEM_OPTIONAL, "Optional features", "可选功能",
	  "Built-in applications and tools", "内置应用与工具" },
	{ PAGE_SYSTEM_INFO, "System information", "系统信息",
	  "Hardware, memory, display and OS", "硬件、内存、显示与系统" },
};

#define SYS_ITEM_COUNT ((int)(sizeof(sys_items) / sizeof(sys_items[0])))

void paint_set_system_menu(const struct window *w)
{
	int x = gui_settings_content_x();
	int wdt = gui_settings_content_w();
	int y = gui_settings_content_y() - gui_set.content_scroll;
	int zh = gui_language_zh();
	int row_h = gui_scale_px(54);

	(void)w;
	for (int i = 0; i < SYS_ITEM_COUNT; i++) {
		int hover = settings_in_rect(cursor_x, cursor_y, x, y, wdt, row_h);
		u32 color = 0x3b82f6;

		draw_settings_card(x, y, wdt, row_h);
		if (hover)
			gui_blend_round_rect(x, y, wdt, row_h, SET_CARD_RADIUS,
					     gui_theme_is_dark() ? 0xffffff : 0x000000, 10);
		gui_fill_round_rect(x + gui_scale_px(16), y + (row_h - gui_scale_px(28)) / 2,
				    gui_scale_px(28), gui_scale_px(28),
				    gui_scale_px(7), color);
		gfx_text_size_transparent(x + gui_scale_px(60), y + gui_scale_px(8),
					  zh ? sys_items[i].zh : sys_items[i].en,
					  gui_theme_text(), FONT_PX_BODY);
		gfx_text_size_transparent(x + gui_scale_px(60), y + gui_scale_px(29),
					  zh ? sys_items[i].desc_zh : sys_items[i].desc_en,
					  gui_theme_muted(), FONT_PX_CAPTION);
		{
			int chx = x + wdt - gui_scale_px(18);
			int chy = y + row_h / 2;

			for (int k = 0; k < 4; k++) {
				gfx_pixel(chx - k + 1, chy - k, gui_theme_muted());
				gfx_pixel(chx - k + 1, chy + k, gui_theme_muted());
			}
		}
		y += row_h + gui_scale_px(6);
	}
}

int click_set_system_menu(int x, int y)
{
	int cx = gui_settings_content_x();
	int cw = gui_settings_content_w();
	int ry = gui_settings_content_y() - gui_set.content_scroll;
	int row_h = gui_scale_px(54);

	if (x < cx || x >= cx + cw)
		return 0;
	for (int i = 0; i < SYS_ITEM_COUNT; i++) {
		if (y >= ry && y < ry + row_h) {
			settings_goto(sys_items[i].page);
			return 1;
		}
		ry += row_h + gui_scale_px(6);
	}
	return 0;
}

static void draw_usage_bar(int x, int y, int w, int pct)
{
	if (pct < 0)
		pct = 0;
	if (pct > 100)
		pct = 100;
	gui_fill_round_rect(x, y, w, gui_scale_px(8), gui_scale_px(4),
			    gui_theme_layer());
	if (pct > 0)
		gui_fill_round_rect(x, y, w * pct / 100, gui_scale_px(8),
				    gui_scale_px(4), COL_ACCENT);
}

void paint_set_storage(const struct window *w)
{
	int x = gui_settings_content_x();
	int cw = gui_settings_content_w();
	int y = gui_settings_content_y() - gui_set.content_scroll;
	int zh = gui_language_zh();
	struct io_statfs st;
	char buf[128];
	int pct = 0;
	u64 total = 0, freeb = 0;

	(void)w;
	draw_settings_section_label(x + gui_scale_px(4), y + gui_scale_px(6),
				    zh ? "本地存储" : "Local storage");
	y += gui_scale_px(28);
	draw_settings_card(x, y, cw, gui_scale_px(170));
	if (io_fs_statfs("/iron", &st) == 0) {
		total = st.total_blocks * st.block_size;
		freeb = st.free_blocks * st.block_size;
		if (total > 0)
			pct = (int)((total - freeb) * 100 / total);
		snprintf(buf, sizeof(buf), zh ?
			 "系统卷 /iron：已用 %llu MB / 共 %llu MB" :
			 "System volume /iron: %llu MB used of %llu MB",
			 (unsigned long long)((total - freeb) >> 20),
			 (unsigned long long)(total >> 20));
	} else {
		snprintf(buf, sizeof(buf), zh ? "系统卷 /iron：未挂载" :
			 "System volume /iron: not mounted");
	}
	gfx_text_size_transparent(x + gui_scale_px(18), y + gui_scale_px(16),
				  buf, gui_theme_text(), FONT_PX_BODY);
	draw_usage_bar(x + gui_scale_px(18), y + gui_scale_px(46),
		       cw - gui_scale_px(36), pct);
	snprintf(buf, sizeof(buf), zh ? "已使用 %d%%" : "%d%% used", pct);
	gfx_text_size_transparent(x + gui_scale_px(18), y + gui_scale_px(64),
				  buf, gui_theme_muted(), FONT_PX_CAPTION);

	if (fat32_ready()) {
		snprintf(buf, sizeof(buf), zh ? "FAT32 数据卷 /disk 已挂载（可读写）" :
			 "FAT32 data volume /disk mounted (read/write)");
	} else {
		snprintf(buf, sizeof(buf), zh ? "FAT32 数据卷 /disk 未挂载" :
			 "FAT32 data volume /disk not mounted");
	}
	gfx_text_size_transparent(x + gui_scale_px(18), y + gui_scale_px(92),
				  buf, gui_theme_text(), FONT_PX_CAPTION);
	if (ntfs_mount_count() > 0)
		snprintf(buf, sizeof(buf), zh ? "NTFS 分区：已挂载 %d 个（只读）" :
			 "NTFS partitions: %d mounted (read-only)", ntfs_mount_count());
	else
		snprintf(buf, sizeof(buf), zh ? "NTFS 分区：未检测到" :
			 "NTFS partitions: none detected");
	gfx_text_size_transparent(x + gui_scale_px(18), y + gui_scale_px(116),
				  buf, gui_theme_muted(), FONT_PX_CAPTION);
	y += gui_scale_px(184);

	draw_settings_card(x, y, cw, gui_scale_px(SET_CONTROL_H));
	draw_settings_toggle_row(x, y, cw, gui_scale_px(SET_CONTROL_H),
				 zh ? "存储感知" : "Storage Sense",
				 zh ? "自动清理临时文件并释放空间" :
				 "Automatically free up space by deleting temporary files",
				 gui_cfg()->toggles[T_STORAGE_SENSE],
				 settings_in_rect(cursor_x, cursor_y, x, y, cw,
						  gui_scale_px(SET_CONTROL_H)));
	y += gui_scale_px(SET_CONTROL_H) + gui_scale_px(10);

	draw_settings_card(x, y, cw, gui_scale_px(SET_CONTROL_H));
	draw_settings_link_row(x, y, cw, gui_scale_px(SET_CONTROL_H),
			       zh ? "清理临时文件" : "Clean up temporary files",
			       zh ? "删除 /iron/cfg 下的临时配置副本" :
			       "Remove temporary configuration copies in /iron/cfg",
			       0, settings_in_rect(cursor_x, cursor_y, x, y, cw,
						   gui_scale_px(SET_CONTROL_H)));
}

int click_set_storage(int x, int y)
{
	int cx = gui_settings_content_x();
	int cw = gui_settings_content_w();
	int top = gui_settings_content_y() - gui_set.content_scroll;
	int ry = top + gui_scale_px(28) + gui_scale_px(184);
	int row_h = gui_scale_px(SET_CONTROL_H);
	struct iron_settings *s = gui_cfg();

	if (x < cx || x >= cx + cw)
		return 0;
	if (settings_in_rect(x, y, cx, ry, cw, row_h)) {
		s->toggles[T_STORAGE_SENSE] = s->toggles[T_STORAGE_SENSE] ? 0 : 1;
		gui_settings_commit();
		return 1;
	}
	ry += row_h + gui_scale_px(10);
	if (settings_in_rect(x, y, cx, ry, cw, row_h)) {
		io_unlink("/iron/cfg/settings.tmp");
		settings_notify(gui_language_zh() ? "临时文件已清理" :
				"Temporary files cleaned");
		return 1;
	}
	return 0;
}

struct component_row {
	const char *en, *zh;
	const char *status_en, *status_zh;
};

static const struct component_row component_rows[] = {
	{ "Desktop shell", "桌面外壳", "Running", "运行中" },
	{ "Window manager", "窗口管理器", "Running", "运行中" },
	{ "Settings", "设置", "Running", "运行中" },
	{ "File manager", "文件管理器", "Ready", "就绪" },
	{ "Console shell", "控制台 Shell", "Running", "运行中" },
	{ "Network stack", "网络协议栈", "Ready", "就绪" },
	{ "Storage (FAT32 / ext2 / NTFS)", "存储 (FAT32 / ext2 / NTFS)", "Ready", "就绪" },
	{ "Security and authentication", "安全与身份验证", "Active", "已启用" },
	{ "Boot splash and recovery", "开机画面与恢复", "Active", "已启用" },
	{ "Input (xHCI HID / PS2)", "输入 (xHCI HID / PS2)", "Ready", "就绪" },
	{ "Locale and timezone", "区域与时区", "Active", "已启用" },
};

void paint_set_components(const struct window *w)
{
	int x = gui_settings_content_x();
	int cw = gui_settings_content_w();
	int y = gui_settings_content_y() - gui_set.content_scroll;
	int zh = gui_language_zh();
	int row_h = gui_scale_px(50);

	(void)w;
	draw_settings_section_label(x + gui_scale_px(4), y + gui_scale_px(4),
				    zh ? "系统组件与内置服务" : "System components and services");
	y += gui_scale_px(28);
	for (unsigned i = 0; i < sizeof(component_rows) / sizeof(component_rows[0]); i++) {
		draw_settings_card(x, y, cw, row_h);
		gui_fill_circle(x + gui_scale_px(22), y + row_h / 2,
				gui_scale_px(5), 0x16a34a);
		gfx_text_size_transparent(x + gui_scale_px(40),
					  y + (row_h - font_line_height(FONT_PX_BODY)) / 2,
					  zh ? component_rows[i].zh : component_rows[i].en,
					  gui_theme_text(), FONT_PX_BODY);
		{
			const char *st = zh ? component_rows[i].status_zh : component_rows[i].status_en;
			int tw = gfx_text_width_size(st, FONT_PX_CAPTION);

			gfx_text_size_transparent(x + cw - tw - gui_scale_px(16),
						  y + (row_h - font_line_height(FONT_PX_CAPTION)) / 2,
						  st, 0x16a34a, FONT_PX_CAPTION);
		}
		y += row_h + gui_scale_px(5);
	}
}

int click_set_components(int x, int y)
{
	(void)x;
	(void)y;
	return 0;
}

static void info_line(int x, int y, int w, const char *label,
		      const char *value)
{
	gfx_text_size_transparent(x + gui_scale_px(16), y, label,
				  gui_theme_muted(), FONT_PX_CAPTION);
	gfx_text_size_transparent(x + w / 3, y, value, gui_theme_text(),
				  FONT_PX_BODY);
}

void paint_set_system_info(const struct window *w)
{
	int x = gui_settings_content_x();
	int cw = gui_settings_content_w();
	int y = gui_settings_content_y() - gui_set.content_scroll;
	int zh = gui_language_zh();
	char buf[160];
	char val[128];
	int card_h = gui_scale_px(330);

	(void)w;
	draw_settings_section_label(x + gui_scale_px(4), y + gui_scale_px(4),
				    zh ? "设备规格" : "Device specifications");
	y += gui_scale_px(28);
	draw_settings_card(x, y, cw, card_h);
	info_line(x, y + gui_scale_px(18), cw, zh ? "设备名称" : "Device name", "IRONOS-PC");
	info_line(x, y + gui_scale_px(50), cw, zh ? "处理器" : "Processor", "x86_64 (QEMU / PC)");
	snprintf(val, sizeof(val), "%llu MiB (%llu MiB %s)",
		 (unsigned long long)(io_memory_total() >> 20),
		 (unsigned long long)(io_memory_free() >> 20),
		 zh ? "可用" : "free");
	info_line(x, y + gui_scale_px(82), cw, zh ? "已安装内存" : "Installed RAM", val);
	snprintf(val, sizeof(val), "%u x %u", (unsigned)gfx_width(),
		 (unsigned)gfx_height());
	info_line(x, y + gui_scale_px(114), cw, zh ? "显示" : "Display", val);
	snprintf(val, sizeof(val), "IronOS %s", IRONOS_VERSION);
	info_line(x, y + gui_scale_px(146), cw, zh ? "系统版本" : "OS build", val);
	info_line(x, y + gui_scale_px(178), cw, zh ? "系统类型" : "System type",
		  zh ? "64 位操作系统，x86_64 UEFI" : "64-bit OS, x86_64 UEFI");
	{
		u32 up = (u32)io_uptime_seconds();

		snprintf(val, sizeof(val), "%02u:%02u:%02u", up / 3600,
			 (up / 60) % 60, up % 60);
		info_line(x, y + gui_scale_px(210), cw, zh ? "运行时间" : "Uptime", val);
	}
	if (net_ready()) {
		u32 ip = net_local_ip();

		snprintf(val, sizeof(val), "%s  %u.%u.%u.%u", net_device_name(),
			 (unsigned)(ip & 0xff), (unsigned)((ip >> 8) & 0xff),
			 (unsigned)((ip >> 16) & 0xff), (unsigned)((ip >> 24) & 0xff));
	} else {
		snprintf(val, sizeof(val), "%s", zh ? "未连接" : "Disconnected");
	}
	info_line(x, y + gui_scale_px(242), cw, zh ? "网络" : "Network", val);
	snprintf(val, sizeof(val), "%u / %u", (unsigned)io_pages_free_count(),
		 (unsigned)io_pages_total());
	info_line(x, y + gui_scale_px(274), cw, zh ? "物理页" : "Physical pages", val);
	{
		char tz[80];

		io_locale_tz_label(gui_cfg()->timezone_index, zh, tz, sizeof(tz));
		info_line(x, y + gui_scale_px(302), cw, zh ? "时区" : "Time zone", tz);
	}
	y += card_h + gui_scale_px(14);

	draw_settings_section_label(x + gui_scale_px(4), y, zh ? "相关链接" : "Related links");
	y += gui_scale_px(22);
	draw_settings_card(x, y, cw, gui_scale_px(SET_CONTROL_H));
	draw_settings_link_row(x, y, cw, gui_scale_px(SET_CONTROL_H),
			       zh ? "系统组件" : "System components",
			       zh ? "查看内置服务与驱动状态" : "Review services and drivers",
			       0, settings_in_rect(cursor_x, cursor_y, x, y, cw,
						   gui_scale_px(SET_CONTROL_H)));
	snprintf(buf, sizeof(buf), "%s", zh ? "高级系统设置已包含在内" :
		 "Advanced system settings included");
	(void)buf;
}

int click_set_system_info(int x, int y)
{
	int cx = gui_settings_content_x();
	int cw = gui_settings_content_w();
	int top = gui_settings_content_y() - gui_set.content_scroll;
	int ry = top + gui_scale_px(28) + gui_scale_px(330) + gui_scale_px(14) +
		 gui_scale_px(22);

	if (settings_in_rect(x, y, cx, ry, cw, gui_scale_px(SET_CONTROL_H))) {
		settings_goto(PAGE_SYSTEM_COMPONENTS);
		return 1;
	}
	return 0;
}
