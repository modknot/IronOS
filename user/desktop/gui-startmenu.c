// SPDX-License-Identifier: GPL-2.0

#include <ironos/io/gfx.h>
#include <ironos/io/string.h>
#include <ironos/io/types.h>
#include <ironos/version.h>

#include "gui.h"

#define SM_BG	gui_theme_card()

static const char *const desc_en[APP_COUNT + 1] = {
	"Console", "Files", "System info", "Clock", "Network", "All settings",
	"Text editor", "Image viewer", "Package manager", "Calculator", "Shut down"
};
static const char *const desc_zh[APP_COUNT + 1] = {
	"命令行", "文件管理", "系统信息", "时钟", "网络", "所有设置",
	"文本编辑器", "图片查看器", "软件包管理", "计算器", "关机"
};

void draw_start_menu(void)
{
	int anim = gui_start_progress();
	int top = gui_start_panel_top();
	int x = gui_start_panel_x();
	int zh = gui_language_zh();
	int i;

	if (anim <= 0)
		return;

	gui_draw_shadow(x, top, START_W, START_H, START_RADIUS,
			gui_scale_px(20), 120);

	/* Frosted acrylic surface with a soft tinted top band. */
	gfx_blur_area_round(x, top, START_W, START_H, gui_scale_px(12),
			    START_RADIUS);
	gui_blend_round_rect(x, top, START_W, START_H, START_RADIUS, SM_BG, 238);
	gui_acrylic_noise(x, top, START_W, START_H, START_RADIUS, 5);
	gui_blend_round_top_rect(x, top, START_W, gui_scale_px(110), START_RADIUS,
				 gui_theme_surface(), 150);
	gui_round_rect_outline(x, top, START_W, START_H, START_RADIUS,
			       gui_theme_stroke(), 1);
	gui_top_highlight(x, top, START_W, START_RADIUS, 30);

	/* Search field at the top, centered. */
	{
		int sx = x + gui_scale_px(28);
		int sy = top + gui_scale_px(24);
		int sw = START_W - gui_scale_px(56);
		int sh = gui_scale_px(34);

		gui_fill_round_rect(sx, sy, sw, sh, sh / 2, gui_theme_surface());
		gui_round_rect_outline(sx, sy, sw, sh, sh / 2,
				       gui_theme_stroke(), 1);
		gui_circle_outline(sx + gui_scale_px(17), sy + gui_scale_px(15),
				   gui_scale_px(5), gui_theme_muted());
		gfx_fill(sx + gui_scale_px(21), sy + gui_scale_px(19),
			 gui_scale_px(5), gui_scale_px(2), gui_theme_muted());
		gfx_text_size_transparent(sx + gui_scale_px(32),
					  sy + (sh - font_line_height(FONT_PX_CAPTION)) / 2,
					  gui_l("Search for apps, settings and documents", "搜索应用、设置和文档"),
					  gui_theme_muted(), FONT_PX_CAPTION);
	}

	gfx_text_bold_size_transparent(x + gui_scale_px(30),
				       top + gui_scale_px(76),
				       gui_l("Pinned", "已固定"),
				       gui_theme_text(), FONT_PX_BODY);

	/* Pinned app grid: 4 columns, icons above centered labels. */
	for (i = 0; i < APP_COUNT + 1; i++) {
		int tx, ty, tw, th;
		int hover;
		int art = gui_scale_px(34);
		const char *name = i < APP_COUNT ? gui_app_name(i) :
				   gui_l("Power", "电源");
		int label_w;

		gui_start_tile_rect(i, &tx, &ty, &tw, &th);
		hover = gui_start_open && gui_start_tile_at(cursor_x, cursor_y) == i;
		if (hover) {
			gui_fill_round_rect(tx, ty, tw, th, FLUENT_RADIUS_CONTROL,
					    gui_theme_control_hover());
		}
		draw_app_icon(i, tx + (tw - art) / 2, ty + gui_scale_px(10), art);
		label_w = gfx_text_width_size(name, FONT_PX_CAPTION);
		gfx_text_size_transparent(tx + (tw - label_w) / 2,
					  ty + gui_scale_px(54), name,
					  gui_theme_text(), FONT_PX_CAPTION);
		(void)desc_en;
		(void)desc_zh;
	}

	/* Recommended items (recent apps). */
	{
		int ry = top + gui_scale_px(376);

		gfx_text_bold_size_transparent(x + gui_scale_px(30), ry,
					       gui_l("Recommended", "推荐的项目"),
					       gui_theme_text(), FONT_PX_BODY);
		static const int rec_apps[3] = { APP_TERMINAL, APP_FILES, APP_SETTINGS };
		for (int k = 0; k < 3; k++) {
			int tx, ty, tw, th;
			int app = rec_apps[k];

			gui_start_tile_rect(APP_COUNT + 1 + k, &tx, &ty, &tw, &th);
			int hover = gui_start_open &&
				    gui_start_tile_at(cursor_x, cursor_y) == APP_COUNT + 1 + k;
			if (hover)
				gui_fill_round_rect(tx, ty, tw, th, FLUENT_RADIUS_CONTROL,
						    gui_theme_control_hover());
			draw_app_icon(app, tx + gui_scale_px(4),
				      ty + (th - gui_scale_px(24)) / 2,
				      gui_scale_px(24));
			gfx_text_size_transparent(tx + gui_scale_px(38),
						  ty + (th - font_line_height(FONT_PX_BODY)) / 2,
						  gui_app_name(app),
						  gui_theme_text(), FONT_PX_BODY);
			gfx_text_size_transparent(tx + tw - gfx_text_width_size(
							gui_l("Recently added", "最近使用"), FONT_PX_CAPTION) -
						  gui_scale_px(8),
						  ty + (th - font_line_height(FONT_PX_CAPTION)) / 2,
						  gui_l("Recently added", "最近使用"),
						  gui_theme_muted(), FONT_PX_CAPTION);
		}
	}

	/* Bottom account strip. */
	gfx_blend_fill(x + gui_scale_px(24), top + START_H - gui_scale_px(58),
		       START_W - gui_scale_px(48), 1, gui_theme_text(), 24);
	gui_fill_circle(x + gui_scale_px(42), top + START_H - gui_scale_px(30),
			gui_scale_px(14), gui_theme_surface());
	gui_circle_outline(x + gui_scale_px(42), top + START_H - gui_scale_px(30),
			   gui_scale_px(14), gui_theme_stroke());
	gfx_text_size_transparent(x + gui_scale_px(36),
				  top + START_H - gui_scale_px(38), "A",
				  gui_theme_text(), FONT_PX_CAPTION);
	gfx_text_size_transparent(x + gui_scale_px(64),
				  top + START_H - gui_scale_px(39),
				  gui_l("Administrator", "管理员"),
				  gui_theme_text(), FONT_PX_BODY);
	{
		const char *ver = "IronOS " IRONOS_VERSION;
		int vw = gfx_text_width_size(ver, FONT_PX_CAPTION);

		gfx_text_size_transparent(x + START_W - vw - gui_scale_px(26),
					  top + START_H - gui_scale_px(36), ver,
					  gui_theme_muted(), FONT_PX_CAPTION);
	}
}
