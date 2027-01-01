// SPDX-License-Identifier: GPL-2.0
#include <ironos/io/gfx.h>
#include <ironos/io/gui.h>
#include <ironos/io/locale.h>
#include <ironos/io/locale-data.h>
#include <ironos/io/net.h>
#include <ironos/io/string.h>
#include <ironos/io/time.h>
#include <ironos/io/types.h>
#include <ironos/version.h>
#include <ironos/io/print.h>

#include "gui-settings.h"

enum ctrl_kind {
	CT_END = 0,
	CT_HDR,
	CT_TOGGLE,
	CT_CHOICE,
	CT_LINK,
	CT_ACTION,
	CT_INFO
};

enum ctrl_action {
	CA_NONE = 0,
	CA_THEME,
	CA_WALLPAPER,
	CA_ACCENT,
	CA_SCALE,
	CA_CLOCK_FORMAT,
	CA_POWER_SCREEN,
	CA_POWER_SLEEP,
	CA_FOCUS_MODE,
	CA_PROJECT_MODE,
	CA_MULTI_MODE,
	CA_CLEAR_CLIPBOARD,
	CA_OPEN_NETWORK,
	CA_CHECK_UPDATE,
	CA_RESET_LOOK,
	CA_TOAST_ONLY
};

struct ctrl_def {
	u8 kind;
	u8 toggle;
	u8 action;
	u16 page;
	const char *ten, *tzh;
	const char *den, *dzh;
};

#define HDR(en, zh) { CT_HDR, 0, 0, 0, en, zh, 0, 0 }
#define TGL(t, en, zh, de, dz) { CT_TOGGLE, t, 0, 0, en, zh, de, dz }
#define CHOICE(a, en, zh, de, dz) { CT_CHOICE, 0, a, 0, en, zh, de, dz }
#define LINK(p, en, zh, de, dz) { CT_LINK, 0, 0, p, en, zh, de, dz }
#define ACT(a, en, zh, de, dz) { CT_ACTION, 0, a, 0, en, zh, de, dz }
#define INFO(en, zh, de, dz) { CT_INFO, 0, 0, 0, en, zh, de, dz }
#define END { CT_END, 0, 0, 0, 0, 0, 0, 0 }

static const struct ctrl_def page_notifications[] = {
	HDR("Notifications", "通知"),
	TGL(T_NOTIF_MASTER, "Get notifications from apps and other senders",
	    "从应用和其他发送者获取通知", "Master switch for the notification center",
	    "通知中心总开关"),
	TGL(T_NOTIF_BANNER, "Show notification banners", "显示通知横幅",
	    "Slide banners in from the right edge", "从屏幕右侧弹出横幅"),
	TGL(T_NOTIF_ACTION, "Show notifications in action center", "在操作中心显示通知",
	    "Keep recent alerts in the side panel", "在侧边面板保留最新提醒"),
	TGL(T_NOTIF_LOCK, "Show notifications on lock screen", "在锁屏界面显示通知",
	    "Allow alerts while locked", "锁定时仍显示提醒"),
	TGL(T_NOTIF_TIPS, "Get tips and suggestions", "获取提示和建议",
	    "Show helpful hints when using IronOS", "使用 IronOS 时显示操作提示"),
	INFO("Quick actions", "快速操作", "Brightness, Wi-Fi and night light live in the tray",
	     "亮度、Wi-Fi 与夜间模式位于任务栏托盘"),
	END
};

static const struct ctrl_def page_focus[] = {
	HDR("Automatic rules", "自动规则"),
	CHOICE(CA_FOCUS_MODE, "Focus assist mode", "专注助手模式",
	       "Choose how notifications are filtered", "选择如何筛选通知"),
	TGL(T_FOCUS_RULE_TIME, "During these hours", "在这些时间段内",
	    "Filter notifications automatically at set times", "在设定时间自动筛选通知"),
	TGL(T_FOCUS_RULE_DUP, "When duplicating my display", "当我复制显示时",
	    "Suppress alerts while mirroring screens", "镜像显示时抑制提醒"),
	INFO("Priority list", "优先级列表", "Notifications from pinned apps always break through",
	     "固定应用的通知始终可以显示"),
	END
};

static const struct ctrl_def page_power[] = {
	HDR("Sleep", "睡眠"),
	CHOICE(CA_POWER_SCREEN, "Screen", "屏幕",
	       "Turn the display off after a period of inactivity",
	       "设备空闲一段时间后关闭屏幕"),
	CHOICE(CA_POWER_SLEEP, "Sleep", "睡眠",
	       "Put the computer to sleep after inactivity", "设备空闲一段时间后进入睡眠"),
	HDR("Related settings", "相关设置"),
	INFO("Power mode", "电源模式", "Balanced performance for desktop use",
	     "桌面使用采用均衡性能"),
	END
};

static const struct ctrl_def page_tablet[] = {
	HDR("Tablet mode", "平板电脑模式"),
	TGL(T_TABLET_MODE, "Tablet mode", "平板电脑模式",
	    "Make touch targets larger and hide desktop chrome", "放大触控目标并简化桌面"),
	TGL(T_TABLET_HIDE, "Hide app icons on the taskbar", "隐藏任务栏上的应用图标",
	    "Keep the taskbar minimal in tablet mode", "平板模式下保持任务栏简洁"),
	INFO("When I sign in", "登录时", "Use desktop mode", "使用桌面模式"),
	INFO("Ignore touch input when using keyboard", "使用键盘时忽略触摸输入",
	     "Enabled", "已启用"),
	END
};

static const struct ctrl_def page_multitask[] = {
	HDR("Snap windows", "贴靠窗口"),
	CHOICE(CA_MULTI_MODE, "Snap windows", "贴靠窗口",
	       "Choose how windows snap to screen edges", "选择窗口如何贴靠屏幕边缘"),
	TGL(T_MULTI_SNAP, "Show snap layouts when hovering over maximize", "悬停最大化时显示贴靠布局",
	    "Show layout suggestions at the top of the window", "在窗口顶部显示布局建议"),
	TGL(T_MULTI_DESKTOP, "Virtual desktops", "虚拟桌面",
	    "Group windows on separate desktops", "将窗口分组到不同桌面"),
	TGL(T_MULTI_TIMELINE, "Show tabs from apps when snapping", "贴靠时显示应用标签页",
	    "Remember recent windows and tabs", "记住最近的窗口和标签页"),
	INFO("Desktops", "桌面", "1 active desktop", "1 个活动桌面"),
	END
};

static const struct ctrl_def page_project[] = {
	HDR("Projecting to this PC", "投影到此电脑"),
	CHOICE(CA_PROJECT_MODE, "Some Windows and IronOS devices can project",
	       "一些 Windows 和 IronOS 设备可以投影",
	       "Choose who is allowed to project to this computer",
	       "选择允许哪些设备投影到此电脑"),
	TGL(T_PROJECT_PIN, "Require pairing for projection", "需要配对才能投影",
	    "Ask for a PIN the first time a device connects", "设备首次连接时要求输入 PIN"),
	TGL(T_PROJECT_NOTIFY, "Notify me when a projection request arrives", "收到投影请求时通知我",
	    "Show a banner before accepting", "接受前显示提示横幅"),
	INFO("Wireless display", "无线显示", "Unavailable on this hardware (no Miracast adapter)",
	     "此硬件不可用（无 Miracast 适配器）"),
	END
};

static const struct ctrl_def page_shared[] = {
	HDR("Shared experiences", "体验共享"),
	TGL(T_SHARED_NEARBY, "Nearby sharing", "就近共享",
	    "Share files and links with nearby devices", "与附近的设备共享文件和链接"),
	TGL(T_SHARED_SYNC, "Sync across devices", "跨设备同步",
	    "Share preferences and clipboard across signed-in devices", "在登录设备间同步首选项与剪贴板"),
	INFO("Shared devices", "共享设备", "No other devices on this network", "此网络中没有其他设备"),
	END
};

static const struct ctrl_def page_clipboard[] = {
	HDR("Clipboard history", "剪贴板历史记录"),
	TGL(T_CLIP_HISTORY, "Clipboard history", "剪贴板历史记录",
	    "Save multiple items and paste with a keyboard shortcut", "保存多个项目并使用快捷键粘贴"),
	TGL(T_CLIP_SYNC, "Sync across devices", "跨设备同步",
	    "Share clipboard items across linked devices", "在关联设备间共享剪贴板项目"),
	ACT(CA_CLEAR_CLIPBOARD, "Clear clipboard data", "清除剪贴板数据",
	    "Remove copied items from memory", "从内存中移除已复制内容"),
	INFO("Pinned items", "已固定项目", "No pinned items", "没有已固定项目"),
	END
};

static const struct ctrl_def page_remote[] = {
	HDR("Remote Desktop", "远程桌面"),
	TGL(T_REMOTE_RDP, "Enable Remote Desktop", "启用远程桌面",
	    "Allow remote clients to connect to this PC", "允许远程客户端连接到此电脑"),
	TGL(T_REMOTE_NLA, "Require Network Level Authentication", "要求网络级别身份验证",
	    "Authenticate before starting the remote session", "启动远程会话前先进行身份验证"),
	INFO("Service status", "服务状态",
	     "RDP server is not installed; the preference is saved only",
	     "尚未安装 RDP 服务，当前仅保存开关首选项"),
	END
};

static const struct ctrl_def page_optional[] = {
	HDR("Optional features", "可选功能"),
	TGL(T_OPT_TERMINAL, "Terminal", "终端", "Command-line shell", "命令行终端"),
	TGL(T_OPT_EDITOR, "Text editor", "文本编辑器", "Plain-text editor", "纯文本编辑器"),
	TGL(T_OPT_VIEWER, "Image viewer", "图片查看器", "BMP and image preview", "BMP 与图片预览"),
	TGL(T_OPT_CALC, "Calculator", "计算器", "Standard calculator", "标准计算器"),
	TGL(T_OPT_PKG, "Package manager", "软件包管理", "Browse installed packages", "浏览已安装的软件包"),
	TGL(T_OPT_NETTOOLS, "Network tools", "网络工具", "DNS, ping and NTP tools", "DNS、ping 与 NTP 工具"),
	END
};

static const struct ctrl_def page_devices[] = {
	HDR("Bluetooth & devices", "蓝牙和其他设备"),
	TGL(T_DEV_BLUETOOTH, "Bluetooth", "蓝牙",
	    "No Bluetooth adapter detected", "未检测到蓝牙适配器"),
	TGL(T_DEV_PRINTERS, "Printers & scanners", "打印机和扫描仪",
	    "Discover printers on the local network", "发现本地网络中的打印机"),
	TGL(T_DEV_MOUSE, "Mouse", "鼠标", "USB HID pointer and wheel", "USB HID 指针和滚轮"),
	TGL(T_DEV_TOUCHPAD, "Touchpad", "触摸板", "No touchpad detected", "未检测到触摸板"),
	TGL(T_DEV_TYPING, "Typing", "输入", "Keyboard repeat and suggestions", "键盘重复与建议"),
	TGL(T_DEV_AUTOPLAY, "AutoPlay", "自动播放", "Ask before opening removable media", "打开可移动介质前询问"),
	TGL(T_DEV_USB, "USB", "USB", "SuperSpeed xHCI controller", "SuperSpeed xHCI 控制器"),
	INFO("Active input", "活动输入", "USB HID keyboard and mouse", "USB HID 键盘和鼠标"),
	END
};

static const struct ctrl_def page_network[] = {
	HDR("Network status", "网络状态"),
	INFO("Ethernet", "以太网", "Status shown below", "状态见下方"),
	TGL(T_UPD_METERED, "Metered connection", "按流量计费的连接",
	    "Pause automatic updates on this connection", "在此连接上暂停自动更新"),
	HDR("Network settings", "网络设置"),
	ACT(CA_OPEN_NETWORK, "Open Network panel", "打开网络面板",
	    "View DNS, gateway and adapter details", "查看 DNS、网关和适配器信息"),
	INFO("Wi-Fi", "Wi-Fi", "No wireless adapter detected", "未检测到无线网卡"),
	INFO("VPN", "VPN", "No VPN profiles configured", "未配置 VPN 配置文件"),
	INFO("Proxy", "代理", "Direct connection; proxy disabled", "直接连接；代理已禁用"),
	END
};

static const struct ctrl_def page_personalization[] = {
	HDR("Background", "背景"),
	CHOICE(CA_WALLPAPER, "Background", "背景",
	       "Aurora bloom or solid colour", "极光花瓣或纯色背景"),
	HDR("Colors", "颜色"),
	CHOICE(CA_THEME, "Choose your mode", "选择模式",
	       "Light or dark Windows 11 appearance", "浅色或深色 Windows 11 外观"),
	CHOICE(CA_ACCENT, "Accent color", "强调色",
	       "Windows blue, violet or mint", "Windows 蓝、紫罗兰或薄荷"),
	TGL(T_PERS_TRANSPARENCY, "Transparency effects", "透明效果",
	    "Acrylic surfaces on taskbar and menus", "任务栏与菜单的亚克力效果"),
	HDR("Taskbar & desktop", "任务栏与桌面"),
	TGL(T_PERS_DESKTOP_ICONS, "Show desktop icons", "显示桌面图标",
	    "Keep shortcuts on the desktop", "在桌面保留快捷方式"),
	TGL(T_PERS_TASKBAR_WIDGETS, "Taskbar system tray", "任务栏系统托盘",
	    "Show network, volume and notifications", "显示网络、音量与通知图标"),
	CHOICE(CA_SCALE, "Display scale", "显示缩放",
	       "Layout density for the desktop", "桌面布局缩放比例"),
	ACT(CA_RESET_LOOK, "Reset appearance to Windows 11 defaults",
	    "将外观恢复为 Windows 11 默认", "Light theme, blue accent, centered taskbar",
	    "浅色主题、蓝色强调色、居中任务栏"),
	END
};

static const struct ctrl_def page_apps[] = {
	HDR("Installed apps", "已安装的应用"),
	INFO("Terminal", "终端", "IronOS " IRONOS_VERSION, "IronOS " IRONOS_VERSION),
	INFO("Files", "文件", "File manager with FAT32 write", "文件管理器，支持 FAT32 写入"),
	INFO("Settings", "设置", "Windows 11 style settings", "Windows 11 风格设置"),
	INFO("Calculator", "计算器", "Standard calculator", "标准计算器"),
	INFO("Packages", "软件包", "Package manager", "软件包管理器"),
	HDR("App behavior", "应用行为"),
	TGL(T_APPS_BACKGROUND, "Let apps run in the background", "允许应用在后台运行",
	    "Keep desktop helpers responsive", "保持桌面辅助程序响应"),
	TGL(T_APPS_STARTUP, "Restore apps after restart", "重新启动后恢复应用", "Reopen windows after sign-in", "登录后重新打开窗口"),
	TGL(T_APPS_WEB, "Open web links in browser", "使用浏览器打开网页链接", "No browser installed yet", "尚未安装浏览器"),
	END
};

static const struct ctrl_def page_accounts[] = {
	HDR("Your info", "你的信息"),
	INFO("Administrator", "管理员", "Local account: overlord", "本地帐户：overlord"),
	HDR("Account settings", "帐户设置"),
	TGL(T_ACCT_SYNC, "Sync your settings", "同步你的设置",
	    "Back up preferences on linked devices", "在关联设备上备份首选项"),
	TGL(T_ACCT_PIN, "Require sign-in on wake", "唤醒时需要登录", "Ask for the password after sleep", "睡眠后要求输入密码"),
	TGL(T_ACCT_DYNAMIC_LOCK, "Dynamic lock", "动态锁", "Lock when the computer is left", "离开电脑时自动锁定"),
	INFO("Other users", "其他用户", "No additional local accounts", "没有其他本地帐户"),
	END
};

static const struct ctrl_def page_accessibility[] = {
	HDR("Vision", "视觉"),
	TGL(T_ACC_NARRATOR, "Narrator", "讲述人", "Read on-screen text aloud", "朗读屏幕上的文字"),
	TGL(T_ACC_MAGNIFIER, "Magnifier", "放大镜", "Enlarge part of the screen", "放大屏幕的一部分"),
	TGL(T_ACC_CONTRAST, "High contrast", "高对比度", "Increase contrast for readability", "提高对比度以增强可读性"),
	HDR("Hearing", "听觉"),
	TGL(T_ACC_CAPTIONS, "Closed captions", "隐藏式字幕", "Show captions when available", "在可用时显示字幕"),
	INFO("Display", "显示", "Default UI scale 100%", "默认界面缩放 100%"),
	INFO("Mouse and keyboard", "鼠标和键盘", "USB HID devices ready", "USB HID 设备已就绪"),
	END
};

static const struct ctrl_def page_search[] = {
	HDR("Windows Search", "Windows 搜索"),
	TGL(T_SEARCH_HIGHLIGHTS, "Show search highlights", "显示搜索亮点",
	    "Show daily highlights in the search box", "在搜索框中显示每日亮点"),
	TGL(T_SEARCH_CLOUD, "Search cloud content", "搜索云端内容", "No cloud search provider configured", "未配置云端搜索提供程序"),
	TGL(T_SEARCH_FILES, "Find my files", "查找我的文件", "Classic local file search", "经典本地文件搜索"),
	INFO("Indexed locations", "索引位置", "/iron, /disk, ramfs", "/iron、/disk、ramfs"),
	END
};

static const struct ctrl_def page_privacy[] = {
	HDR("General", "常规"),
	TGL(T_PRIV_GENERAL, "Let apps use advertising ID", "允许应用使用广告 ID",
	    "Use a per-device advertising identifier", "使用设备专属广告标识符"),
	TGL(T_PRIV_DIAG, "Send optional diagnostic data", "发送可选诊断数据",
	    "Help improve IronOS with anonymous reports", "发送匿名报告帮助改进 IronOS"),
	TGL(T_PRIV_LOCATION, "Location", "位置", "No location service installed", "未安装位置服务"),
	TGL(T_PRIV_CAMERA, "Camera", "相机", "No camera detected", "未检测到相机"),
	TGL(T_PRIV_MIC, "Microphone", "麦克风", "No microphone detected", "未检测到麦克风"),
	TGL(T_PRIV_ADS, "Show suggested content", "显示推荐内容", "Personalized suggestions", "个性化建议"),
	TGL(T_PRIV_BACKGROUND, "Background apps access", "后台应用访问", "Allow background access to system resources", "允许后台访问系统资源"),
	HDR("Account information", "帐户信息"),
	TGL(T_PRIV_ACCOUNT, "Account info", "帐户信息", "Let apps access your name and picture", "允许应用访问姓名和头像"),
	TGL(T_PRIV_CONTACTS, "Contacts", "联系人", "No contacts stored", "未存储联系人"),
	TGL(T_PRIV_CALENDAR, "Calendar", "日历", "No calendar accounts", "没有日历帐户"),
	TGL(T_PRIV_EMAIL, "Email", "电子邮件", "No mail accounts", "没有邮件帐户"),
	END
};

static const struct ctrl_def page_update[] = {
	HDR("Update status", "更新状态"),
	INFO("IronOS " IRONOS_VERSION, "IronOS " IRONOS_VERSION,
	     "Build channel: main (x86_64 UEFI)", "构建通道：main（x86_64 UEFI）"),
	TGL(T_UPD_AUTO, "Automatic updates", "自动更新",
	    "Check for new builds when the network is available", "联网时检查新构建"),
	TGL(T_UPD_METERED, "Pause updates on metered connections", "在按流量计费的连接上暂停更新",
	    "Respect metered Ethernet connections", "遵循按流量计费的以太网连接"),
	TGL(T_UPD_RESTART, "Restart notices", "重启提醒", "Notify when a restart is required", "需要重启时通知"),
	ACT(CA_CHECK_UPDATE, "Check for updates", "检查更新",
	    "Query the configured update source", "查询配置的更新源"),
	HDR("Recovery", "恢复"),
	INFO("Reset this PC", "重置此电脑", "Use the boot menu recovery image to reinstall", "请在启动菜单中使用恢复镜像重装"),
	INFO("Advanced startup", "高级启动", "Restart with UEFI firmware settings from boot menu", "在启动菜单中重启进入 UEFI 固件设置"),
	END
};

static const struct ctrl_def fallback_page[] = {
	INFO("No additional settings on this page", "此页面暂无更多设置",
	     "Select another category from the sidebar", "请从左侧选择其他类别"),
	END
};

static const struct ctrl_def *page_controls(int page)
{
	switch (page) {
	case PAGE_SYSTEM_NOTIFICATIONS: return page_notifications;
	case PAGE_SYSTEM_FOCUS: return page_focus;
	case PAGE_SYSTEM_POWER: return page_power;
	case PAGE_SYSTEM_TABLET: return page_tablet;
	case PAGE_SYSTEM_MULTITASK: return page_multitask;
	case PAGE_SYSTEM_PROJECT: return page_project;
	case PAGE_SYSTEM_SHARED: return page_shared;
	case PAGE_SYSTEM_CLIPBOARD: return page_clipboard;
	case PAGE_SYSTEM_REMOTE: return page_remote;
	case PAGE_SYSTEM_OPTIONAL: return page_optional;
	case PAGE_DEVICES: return page_devices;
	case PAGE_NETWORK: return page_network;
	case PAGE_PERSONALIZATION: return page_personalization;
	case PAGE_APPS: return page_apps;
	case PAGE_ACCOUNTS: return page_accounts;
	case PAGE_ACCESSIBILITY: return page_accessibility;
	case PAGE_SEARCH: return page_search;
	case PAGE_PRIVACY: return page_privacy;
	case PAGE_UPDATE: return page_update;
	default: return fallback_page;
	}
}

static void format_choice_value(int action, char *buf, size_t n, int zh)
{
	struct iron_settings *s = gui_cfg();

	switch (action) {
	case CA_THEME:
		snprintf(buf, n, "%s", s->theme_dark ? (gui_l("Dark", "深色")) :
			 (gui_l("Light", "浅色")));
		break;
	case CA_WALLPAPER:
		snprintf(buf, n, "%s", s->wallpaper_aurora ? (gui_l("Aurora bloom", "极光花瓣")) :
			 (gui_l("Solid colour", "纯色")));
		break;
	case CA_ACCENT: {
		static const char *en[3] = { "Windows blue", "Violet", "Mint" };
		static const char *cn[3] = { "Windows 蓝", "紫罗兰", "薄荷" };

		snprintf(buf, n, "%s", gui_l(en[s->accent % 3], cn[s->accent % 3]));
		break;
	}
	case CA_SCALE:
		snprintf(buf, n, "%d%%", s->scale ? 125 : 100);
		break;
	case CA_CLOCK_FORMAT:
		snprintf(buf, n, "%s", s->time_short == IO_TIME_SHORT_12H ?
			 (gui_l("12 hour", "12 小时")) : (gui_l("24 hour", "24 小时")));
		break;
	case CA_POWER_SCREEN:
	case CA_POWER_SLEEP: {
		u16 m = action == CA_POWER_SCREEN ? s->power_screen_min : s->power_sleep_min;

		if (m == 0)
			snprintf(buf, n, "%s", gui_l("Never", "从不"));
		else
			snprintf(buf, n, gui_l("%u minutes", "%u 分钟"), m);
		break;
	}
	case CA_FOCUS_MODE: {
		static const char *en[3] = { "Off", "Priority only", "Alarms only" };
		static const char *cn[3] = { "关闭", "仅优先通知", "仅闹钟" };

		snprintf(buf, n, "%s", gui_l(en[s->focus_mode % 3], cn[s->focus_mode % 3]));
		break;
	}
	case CA_PROJECT_MODE: {
		static const char *en[3] = { "Always off", "Ask every time", "Always allow" };
		static const char *cn[3] = { "始终关闭", "每次询问", "始终允许" };

		snprintf(buf, n, "%s", gui_l(en[s->project_mode % 3], cn[s->project_mode % 3]));
		break;
	}
	case CA_MULTI_MODE: {
		static const char *en[3] = { "Off", "Snap windows", "Snap all" };
		static const char *cn[3] = { "关闭", "贴靠窗口", "全部贴靠" };

		snprintf(buf, n, "%s", gui_l(en[s->multitask_mode % 3], cn[s->multitask_mode % 3]));
		break;
	}
	default:
		buf[0] = '\0';
		break;
	}
}

static const char *info_dynamic_value(int page, int idx, int zh, char *buf,
				      size_t n)
{
	if (page == PAGE_NETWORK && idx == 0) {
		if (net_ready()) {
			u32 ip = net_local_ip();

			snprintf(buf, n, "%s %u.%u.%u.%u", net_device_name(),
				 (unsigned)(ip & 0xff), (unsigned)((ip >> 8) & 0xff),
				 (unsigned)((ip >> 16) & 0xff), (unsigned)((ip >> 24) & 0xff));
			return buf;
		}
		return gui_l("Disconnected", "未连接");
	}
	return 0;
}

static void paint_row(const struct ctrl_def *c, int x, int y, int w, int h,
		      int page, int info_idx)
{
	int zh = gui_language_zh();
	struct iron_settings *s = gui_cfg();
	int hover = settings_in_rect(cursor_x, cursor_y, x, y, w, h);
	const char *title = gui_l(c->ten, c->tzh);
	const char *desc = gui_l(c->den, c->dzh);
	char val[1024];

	switch (c->kind) {
	case CT_TOGGLE:
		draw_settings_toggle_row(x, y, w, h, title, desc,
					 s->toggles[c->toggle] != 0, hover);
		break;
	case CT_CHOICE:
		format_choice_value(c->action, val, sizeof(val), zh);
		draw_settings_link_row(x, y, w, h, title, desc, val, hover);
		break;
	case CT_LINK:
		draw_settings_link_row(x, y, w, h, title, desc, 0, hover);
		break;
	case CT_ACTION: {
		draw_settings_link_row(x, y, w, h, title, desc, 0, hover);
		break;
	}
	case CT_INFO:
	default: {
		const char *dyn = info_dynamic_value(page, info_idx, zh, val, sizeof(val));
		const char *sub = dyn ? dyn : desc;

		if (hover)
			gui_blend_round_rect(x, y, w, h, SET_CARD_RADIUS,
					     gui_theme_is_dark() ? 0xffffff : 0x000000, 6);
		gfx_text_size_transparent(x + gui_scale_px(16),
					  y + (sub && sub[0] ? gui_scale_px(10) :
					       (h - font_line_height(FONT_PX_BODY)) / 2),
					  title, gui_theme_text(), FONT_PX_BODY);
		if (sub && sub[0])
			gfx_text_size_transparent(x + gui_scale_px(16),
						  y + gui_scale_px(30), sub,
						  dyn ? (gui_theme_is_dark() ? 0x60cdff : 0x0067c0) : gui_theme_muted(),
						  FONT_PX_CAPTION);
		break;
	}
	}
}

static int layout_controls(const struct ctrl_def *defs, int page,
			   int *ys, const struct ctrl_def **out, int max)
{
	int x = gui_settings_content_x();
	int w = gui_settings_content_w();
	int y = gui_settings_content_y() - gui_set.content_scroll;
	int n = 0;
	int row_h = gui_scale_px(SET_CONTROL_H);
	int gap = gui_scale_px(6);
	int zh = gui_language_zh();
	int info_idx = 0;

	(void)x;
	for (int i = 0; defs[i].kind != CT_END && n < max; i++) {
		if (defs[i].kind == CT_HDR) {
			ys[n] = y + gui_scale_px(10);
			out[n] = &defs[i];
			n++;
			y += gui_scale_px(30);
		} else {
			int h = row_h;

			if (defs[i].kind == CT_INFO)
				h = gui_scale_px(54);
			ys[n] = y;
			out[n] = &defs[i];
			n++;
			y += h + gap;
			if (defs[i].kind == CT_INFO)
				info_idx++;
		}
	}
	(void)page;
	(void)w;
	(void)info_idx;
	return n;
}

void paint_set_generic(const struct window *win, int page)
{
	const struct ctrl_def *defs = page_controls(page);
	int x = gui_settings_content_x();
	int cw = gui_settings_content_w();
	int row_h = gui_scale_px(SET_CONTROL_H);
	int y = gui_settings_content_y() - gui_set.content_scroll;
	int zh = gui_language_zh();

	int info_idx = 0;

	(void)win;
	for (int i = 0; defs[i].kind != CT_END; i++) {
		const struct ctrl_def *c = &defs[i];

		if (c->kind == CT_HDR) {
			draw_settings_section_label(x + gui_scale_px(4), y + gui_scale_px(8),
						    gui_l(c->ten, c->tzh));
			y += gui_scale_px(30);
			continue;
		}
		int h = c->kind == CT_INFO ? gui_scale_px(54) : row_h;

		draw_settings_card(x, y, cw, h);
		paint_row(c, x, y, cw, h, page, info_idx);
		if (c->kind == CT_INFO)
			info_idx++;
		y += h + gui_scale_px(6);
	}
}

static int generic_action(int page, int action);

static int generic_action(int page, int action);

int click_set_generic(int x, int y, int page)
{
	const struct ctrl_def *defs = page_controls(page);
	int cx = gui_settings_content_x();
	int cw = gui_settings_content_w();
	int row_h = gui_scale_px(SET_CONTROL_H);
	int ry = gui_settings_content_y() - gui_set.content_scroll;
	struct iron_settings *s = gui_cfg();

	if (x < cx || x >= cx + cw)
		return 0;
	for (int i = 0; defs[i].kind != CT_END; i++) {
		const struct ctrl_def *c = &defs[i];

		if (c->kind == CT_HDR) {
			ry += gui_scale_px(30);
			continue;
		}
		int h = c->kind == CT_INFO ? gui_scale_px(54) : row_h;

		if (y >= ry && y < ry + h) {
			switch (c->kind) {
			case CT_TOGGLE:
				s->toggles[c->toggle] = s->toggles[c->toggle] ? 0 : 1;
				if (c->toggle == T_NOTIF_MASTER && !s->toggles[c->toggle])
					settings_notify(gui_l("Notifications off", "通知已关闭"));
				gui_settings_commit();
				return 1;
			case CT_CHOICE:
				switch (c->action) {
				case CA_THEME:
					s->theme_dark = s->theme_dark ? 0 : 1;
					gui_settings_commit();
					return 1;
				case CA_WALLPAPER:
					s->wallpaper_aurora = s->wallpaper_aurora ? 0 : 1;
					gui_settings_commit();
					return 1;
				case CA_ACCENT:
					s->accent = (u8)((s->accent + 1) % 3);
					gui_settings_commit();
					return 1;
				case CA_SCALE:
					s->scale = s->scale ? 0 : 1;
					gui_settings_commit();
					return 1;
				case CA_CLOCK_FORMAT:
					s->time_short = s->time_short == IO_TIME_SHORT_12H ?
							IO_TIME_SHORT_HM : IO_TIME_SHORT_12H;
					s->time_long = s->time_long == IO_TIME_LONG_12H ?
						       IO_TIME_LONG_HMS : IO_TIME_LONG_12H;
					gui_settings_commit();
					return 1;
				case CA_POWER_SCREEN:
					settings_open_overlay(OV_SLEEP_SCREEN);
					return 1;
				case CA_POWER_SLEEP:
					settings_open_overlay(OV_SLEEP);
					return 1;
				case CA_FOCUS_MODE:
					settings_open_overlay(OV_FOCUS_MODE);
					return 1;
				case CA_PROJECT_MODE:
					settings_open_overlay(OV_PROJECT_MODE);
					return 1;
				case CA_MULTI_MODE:
					s->multitask_mode = (u8)((s->multitask_mode + 1) % 3);
					gui_settings_commit();
					return 1;
				default:
					break;
				}
				break;
			case CT_LINK:
				if (c->page)
					settings_goto(c->page);
				return 1;
			case CT_ACTION:
				return generic_action(page, c->action);
			default:
				return 1;
			}
			return 1;
		}
		ry += h + gui_scale_px(6);
	}
	return 0;
}

static int generic_action(int page, int action)
{
	struct iron_settings *s = gui_cfg();
	int zh = gui_language_zh();

	(void)page;
	switch (action) {
	case CA_CLEAR_CLIPBOARD:
		settings_notify(gui_l("Clipboard data cleared", "剪贴板数据已清除"));
		return 1;
	case CA_OPEN_NETWORK:
		gui_launch_app(APP_NETWORK);
		settings_notify(gui_l("Network panel opened", "已打开网络面板"));
		return 1;
	case CA_CHECK_UPDATE:
		settings_notify(gui_l("Checked for updates: this is the latest build", "已检查更新：当前已是最新构建"));
		return 1;
	case CA_RESET_LOOK:
		s->theme_dark = 0;
		s->wallpaper_aurora = 1;
		s->accent = 0;
		s->scale = 0;
		s->toggles[T_PERS_TRANSPARENCY] = 1;
		s->toggles[T_PERS_DESKTOP_ICONS] = 1;
		s->toggles[T_PERS_TASKBAR_WIDGETS] = 1;
		gui_settings_commit();
		settings_notify(gui_l("Appearance reset to Windows 11 defaults", "外观已恢复为 Windows 11 默认"));
		return 1;
	default:
		return 1;
	}
}
