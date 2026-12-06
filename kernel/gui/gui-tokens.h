/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Painters ask for surface, stroke or control radius; the theme decides
 * which number comes back.
 */
#ifndef _IRONOS_GUI_TOKENS_H
#define _IRONOS_GUI_TOKENS_H

/* Neutral dark theme: surface, layer, card and stroke. */
#define FLUENT_DARK_SURFACE        0x1b1b1b
#define FLUENT_DARK_LAYER          0x202020
#define FLUENT_DARK_CARD           0x2b2b2b
#define FLUENT_DARK_TITLE          0x272727
#define FLUENT_DARK_STROKE         0x3d3d3d
#define FLUENT_DARK_DIVIDER        0x343434
#define FLUENT_DARK_TEXT           0xf5f5f5
#define FLUENT_DARK_TEXT_SECONDARY 0x9d9d9d
#define FLUENT_ACCENT              0x60cdff
#define FLUENT_CRITICAL            0xc42b1c

/* Radii: 6px controls, 10px tiles, 12px cards and overlays, 16px pills. */
#define FLUENT_RADIUS_CONTROL      6
#define FLUENT_RADIUS_CARD         12
#define FLUENT_RADIUS_OVERLAY      12
#define FLUENT_RADIUS_TILE         10
#define FLUENT_RADIUS_PILL         16

/* 4px spacing grid used by the desktop and menus. */
#define FLUENT_SPACE_1             4
#define FLUENT_SPACE_2             8
#define FLUENT_SPACE_3             12
#define FLUENT_SPACE_4             16
#define FLUENT_SPACE_6             24

/* Fluent duration scale.  The compositor is integer-only, values are ms. */
#define FLUENT_DURATION_FAST_MS    150
#define FLUENT_DURATION_NORMAL_MS  200
#define FLUENT_DURATION_SLOW_MS    300

#endif /* _IRONOS_GUI_TOKENS_H */
