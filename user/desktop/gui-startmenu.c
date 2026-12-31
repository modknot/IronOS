/* SPDX-License-Identifier: GPL-2.0 */

#include <ironos/io/gfx.h>
#include <ironos/io/types.h>
#include <ironos/version.h>

#include "gui.h"

#define SM_BG       gui_theme_layer()
#define SM_TILE     gui_theme_card()
#define SM_TILE_LN  gui_theme_stroke()

void draw_start_menu(void)
{
	int h = (int)gfx_height();
	int anim = gui_start_progress();
	int top;
	int x = START_X;
	int i;
	static const char *desc_en[APP_COUNT + 1] = {
		"Console", "Files", "System info", "Clock", "Network", "All settings",
		"Text editor", "Image viewer", "Package manager", "Calculator",
		"Shut down"
	};
	static const char *desc_zh[APP_COUNT + 1] = {
		"命令行", "文件管理", "系统信息", "时钟", "网络", "所有设置",
		"文本编辑器", "图片查看器", "软件包管理", "计算器", "关机"
	};

	if (anim <= 0)
		return;

	/* Slide up from the task bar while the acrylic layer fades in. */
	top = h - TASKBAR_H - START_H - START_GAP +
	      (100 - anim) * gui_scale_px(12) / 100;

	gui_draw_shadow(x, top, START_W, START_H, START_RADIUS,
			gui_scale_px(18), 110);

	/* Frost the desktop behind the panel, then tint it like acrylic. */
	gfx_blur_area_round(x, top, START_W, START_H, gui_scale_px(12),
			    START_RADIUS);
	gui_blend_round_rect(x, top, START_W, START_H, START_RADIUS, SM_BG, 210);
	gui_acrylic_noise(x, top, START_W, START_H, START_RADIUS, 8);
	gui_blend_round_top_rect(x, top, START_W, gui_scale_px(92), START_RADIUS,
				 gui_theme_card(), 60);
	gui_round_rect_outline(x, top, START_W, START_H, START_RADIUS,
			       0x4a4a4a, 1);
	gui_top_highlight(x, top, START_W, START_RADIUS, 45);

	{
		int logo_x = x + gui_scale_px(24);
		int logo_y = top + gui_scale_px(18);
		int logo_w = gfx_text_width_size("IronOS", FONT_PX_SUBTITLE);
		int iron_w = gfx_text_width_size("Iron", FONT_PX_SUBTITLE);

		gfx_text_bold_size_transparent(logo_x, logo_y, "Iron", COL_TEXT,
					       FONT_PX_SUBTITLE);
		gfx_text_bold_size_transparent(logo_x + iron_w, logo_y, "OS",
					       COL_ACCENT, FONT_PX_SUBTITLE);
		gfx_text_size_transparent(logo_x + logo_w + gui_scale_px(8),
					  top + gui_scale_px(24), IRONOS_VERSION,
					  COL_MUTED, FONT_PX_CAPTION);
	}

	gfx_text_size_transparent(x + gui_scale_px(24), top + gui_scale_px(66),
				  gui_l("Pinned", "已固定"), COL_TEXT,
				  FONT_PX_BODY);

	for (i = 0; i < APP_COUNT + 1; i++) {
		int col = i % START_COLS;
		int row = i / START_COLS;
		int tx = x + START_TILES_X + col * (START_TILE_W + START_TILE_GAP);
		int ty = top + START_TILES_Y + row * (START_TILE_H + START_TILE_GAP);
		const char *name = i < APP_COUNT ? gui_app_name(i) :
				   gui_l("Power", "关机");
		const char *desc = gui_language_zh() ? desc_zh[i] : desc_en[i];
		int hover = gui_start_open &&
			    gui_start_tile_at(cursor_x, cursor_y) == i;
		int art = gui_scale_px(36) +
			  (hover ? gui_scale_px(2) : 0);

		gui_draw_shadow(tx, ty, START_TILE_W, START_TILE_H, TILE_RADIUS,
				gui_scale_px(4), 25);
		gui_fill_round_rect(tx, ty, START_TILE_W, START_TILE_H,
				    TILE_RADIUS, SM_TILE);
		gui_blend_round_rect(tx, ty, START_TILE_W, START_TILE_H,
				     TILE_RADIUS, gui_theme_tile_tint(),
				     hover ? 18 : 6);
		gui_fill_round_rect(tx + gui_scale_px(1),
				    ty + gui_scale_px(18), gui_scale_px(3),
				    gui_scale_px(36), gui_scale_px(2), COL_ACCENT);
		gui_round_rect_outline(tx, ty, START_TILE_W, START_TILE_H,
				       TILE_RADIUS,
				       hover ? gui_theme_active_stroke() :
					       SM_TILE_LN, 1);

		draw_app_icon(i, tx + gui_scale_px(14),
			      ty + gui_scale_px(22) -
				      (art - gui_scale_px(36)) / 2, art);
		gfx_text_size_transparent(tx + gui_scale_px(62),
					  ty + gui_scale_px(24), name,
					  COL_TEXT, FONT_PX_BODY);
		gfx_text_size_transparent(tx + gui_scale_px(62),
					  ty + gui_scale_px(48), desc,
					  COL_MUTED, FONT_PX_CAPTION);
	}

	gfx_blend_fill(x + gui_scale_px(24), top + START_H - gui_scale_px(52),
		       START_W - gui_scale_px(48), 1, gui_theme_text(), 24);
	gui_fill_circle(x + gui_scale_px(38), top + START_H - gui_scale_px(24),
			gui_scale_px(11), 0x2d5f7a);
	gui_circle_outline(x + gui_scale_px(38),
			   top + START_H - gui_scale_px(24),
			   gui_scale_px(11), COL_ACCENT);
	gfx_text_transparent(x + gui_scale_px(34),
			     top + START_H - gui_scale_px(32), "A", COL_TEXT);
	gfx_text_transparent(x + gui_scale_px(60),
			     top + START_H - gui_scale_px(32),
			     gui_l("Administrator", "管理员"),
			     COL_TEXT);
}
