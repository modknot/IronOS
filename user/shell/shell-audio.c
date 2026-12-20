/* SPDX-License-Identifier: GPL-2.0 */
#include <kernel/errno.h>
#include <kernel/hda.h>
#include <kernel/printk.h>
#include <kernel/types.h>

#include "shell.h"

void cmd_play(int argc, char **argv)
{
	char path[PATH_MAX];
	int ret;

	if (argc < 2) {
		printk("usage: play <file.wav>\n");
		return;
	}
	if (shell_join_args(argc, argv, 1, path, sizeof(path)) < 0) {
		printk("play: path too long\n");
		return;
	}
	if (path[0] != '/' && path[0] != '.')
		printk("play: relative paths are resolved from /\n");
	ret = hda_play_file(path);
	if (ret < 0) {
		if (ret == -ENODEV)
			printk("play: no HDA output device\n");
		else if (ret == -ENOTSUP)
			printk("play: only 8/16-bit PCM mono/stereo WAV is supported\n");
		else if (ret == -ENOENT)
			printk("play: %s not found\n", path);
		else
			printk("play: cannot play %s (%d)\n", path, ret);
	}
}

void cmd_volume(int argc, char **argv)
{
	u32 value;

	if (argc < 2) {
		printk("volume: %d%%\n", hda_volume());
		return;
	}
	if (shell_parse_uint(argv[1], &value) < 0 || value > 100) {
		printk("usage: volume <0-100>\n");
		return;
	}
	hda_set_volume((int)value);
	printk("volume: %d%%\n", hda_volume());
}