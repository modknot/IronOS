/* SPDX-License-Identifier: GPL-2.0 */
#include <ironos/io/errno.h>
#include <ironos/io/audio.h>
#include <ironos/io/print.h>
#include <ironos/io/types.h>

#include "shell.h"

void cmd_play(int argc, char **argv)
{
	char path[IO_PATH_MAX];
	int ret;

	if (argc < 2) {
		io_print("usage: play <file.wav>\n");
		return;
	}
	if (shell_join_args(argc, argv, 1, path, sizeof(path)) < 0) {
		io_print("play: path too long\n");
		return;
	}
	if (path[0] != '/' && path[0] != '.')
		io_print("play: relative paths are resolved from /\n");
	ret = hda_play_file(path);
	if (ret < 0) {
		if (ret == -ENODEV)
			io_print("play: no HDA output device\n");
		else if (ret == -ENOTSUP)
			io_print("play: only 8/16-bit PCM mono/stereo WAV is supported\n");
		else if (ret == -ENOENT)
			io_print("play: %s not found\n", path);
		else
			io_print("play: cannot play %s (%d)\n", path, ret);
	}
}

void cmd_volume(int argc, char **argv)
{
	u32 value;

	if (argc < 2) {
		io_print("volume: %d%%\n", hda_volume());
		return;
	}
	if (shell_parse_uint(argv[1], &value) < 0 || value > 100) {
		io_print("usage: volume <0-100>\n");
		return;
	}
	hda_set_volume((int)value);
	io_print("volume: %d%%\n", hda_volume());
}