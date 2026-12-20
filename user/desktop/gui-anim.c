/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Animation clock. Integer percentages advanced from the PIT tick, kept
 * in one file so redraw and input share timing without new struct fields.
 */

#include <ironos/io/time.h>
#include <ironos/io/types.h>

#include "gui.h"

int gui_start_open;
int gui_start_anim;
int gui_win_anim[APP_COUNT];
int gui_win_close_anim[APP_COUNT];
int gui_hover_app = -1;
int gui_hover_anim;
int gui_hover_zone;

static u32 anim_last;
static int anim_ready;

static int approach(int value, int target, int step)
{
	if (value < target) {
		value += step;
		if (value > target)
			value = target;
	} else if (value > target) {
		value -= step;
		if (value < target)
			value = target;
	}
	return value;
}

int gui_ease_out(int progress)
{
	int left;

	if (progress <= 0)
		return 0;
	if (progress >= 100)
		return 100;

	/* Fluent decelerate curve: quadratic ease-out, no floating point. */
	left = 100 - progress;
	return 100 - left * left / 100;
}

int gui_ease_in(int progress)
{
	if (progress <= 0)
		return 0;
	if (progress >= 100)
		return 100;

	/* Fluent accelerate curve for dismissals. */
	return progress * progress / 100;
}

int gui_start_progress(void)
{
	return gui_start_open ? gui_ease_out(gui_start_anim) :
			       gui_ease_in(gui_start_anim);
}

int gui_hover_progress(void)
{
	return gui_hover_app >= 0 ? gui_ease_out(gui_hover_anim) :
				   gui_ease_in(gui_hover_anim);
}

void gui_window_opened(int app)
{
	if (app < 0 || app >= APP_COUNT)
		return;

	gui_win_close_anim[app] = 0;
	if (!gui_apps[app].win->visible)
		gui_win_anim[app] = 0;
}

void gui_window_close(int app)
{
	if (app < 0 || app >= APP_COUNT)
		return;
	if (gui_apps[app].win->visible && gui_win_close_anim[app] == 0)
		gui_win_close_anim[app] = 100;
}

void gui_window_closed(int app)
{
	if (app >= 0 && app < APP_COUNT) {
		gui_win_anim[app] = 0;
		gui_win_close_anim[app] = 0;
		gui_apps[app].win->visible = 0;
	}
}

void gui_start_set_open(int open)
{
	gui_start_open = open ? 1 : 0;
	if (gui_start_open && gui_start_anim == 0)
		gui_start_anim = 1;
}

int gui_start_visible(void)
{
	return gui_start_anim > 0 || gui_start_open;
}

void gui_hover_set(int app, int zone)
{
	if (zone < 0 || zone > 2 || app < -1 || app >= APP_COUNT) {
		app = -1;
		zone = 0;
	}
	if (app < 0)
		zone = 0;
	if (app != gui_hover_app || zone != gui_hover_zone)
		gui_hover_anim = 0;
	gui_hover_app = app;
	gui_hover_zone = zone;
}

void gui_anim_tick(void)
{
	u32 now = io_jiffies();
	u32 dt;
	int step;
	int i;
	int j;

	if (!anim_ready) {
		anim_last = now;
		anim_ready = 1;
		return;
	}

	dt = now - anim_last;
	if (dt == 0)
		return;
	anim_last = now;

	/* Full travel in roughly FLUENT_DURATION_NORMAL_MS at the 1 kHz PIT rate. */
	step = (int)(dt * 100 / FLUENT_DURATION_NORMAL_MS);
	if (step < 1)
		step = 1;
	if (step > 100)
		step = 100;

	gui_start_anim = approach(gui_start_anim,
				  gui_start_open ? 100 : 0, step);

	for (i = 0; i < APP_COUNT; i++) {
		if (!gui_apps[i].win->visible)
			continue;

		if (gui_win_close_anim[i] > 0) {
			gui_win_close_anim[i] = approach(gui_win_close_anim[i], 0, step);
			if (gui_win_close_anim[i] == 0) {
				gui_apps[i].win->visible = 0;
				gui_win_anim[i] = 0;
				if (top_win == gui_apps[i].win) {
					top_win = 0;
					for (j = 0; j < APP_COUNT; j++) {
						if (gui_apps[j].win->visible)
							top_win = gui_apps[j].win;
					}
				}
			}
			continue;
		}

		gui_win_anim[i] = approach(gui_win_anim[i], 100, step);
	}

	gui_hover_anim = approach(gui_hover_anim, gui_hover_app >= 0 ? 100 : 0,
				  step);
}

int gui_anim_active(void)
{
	int i;

	if (gui_start_anim != (gui_start_open ? 100 : 0))
		return 1;
	if (gui_hover_anim != (gui_hover_app >= 0 ? 100 : 0))
		return 1;

	for (i = 0; i < APP_COUNT; i++) {
		if (!gui_apps[i].win->visible)
			continue;
		if (gui_win_close_anim[i] > 0)
			return 1;
		if (gui_win_anim[i] < 100)
			return 1;
	}

	return 0;
}
