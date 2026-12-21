/* SPDX-License-Identifier: GPL-2.0 */
#include "ironos_rt.h"
#include <ironos/io/io.h>

int ironos_main(int argc, char **argv)
{
	struct io_statfs st;
	char *message = argc > 1 ? argv[1] : "hello from the IronOS SDK";

	io_print("%s\n", message);
	if (io_fs_statfs("/iron", &st) == 0)
		io_print("ironfs: %llu KiB free\n",
			 (unsigned long long)(st.free_blocks * st.block_size / 1024));
	return 0;
}
