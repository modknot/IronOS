#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0
# Build the IronOS user runtime, bundled .apc programs, and the .mexi package.
set -euo pipefail

root=$(cd "$(dirname "$0")/.." && pwd)
out="$root/build/apps"
mkdir -p "$out"

cc_base=(zig cc -target x86_64-freestanding-none -O2 -fPIC -nostdlib
	 -fno-builtin -Wall -Wextra -I"$root/include" -I"$root/user/runtime")

"${cc_base[@]}" -c -o "$out/ironos_rt.o" "$root/user/runtime/ironos_rt.c"
for app in edit files procs; do
	"${cc_base[@]}" -c -o "$out/$app.o" "$root/user/apps/$app.c"
	zig ld.lld -shared --hash-style=sysv -e _start \
		-o "$out/$app.apc" "$out/ironos_rt.o" "$out/$app.o"
done

cc -std=gnu11 -O2 -Wall -Wextra -o "$out/mexi-pack" "$root/tools/mexi-pack.c"
"$out/mexi-pack" pack ironos-apps 1.0 "$out/ironos-apps-1.0.mexi" \
	--app edit.apc "$out/edit.apc" \
	--app files.apc "$out/files.apc" \
	--app procs.apc "$out/procs.apc"

ls -l "$out"/*.apc "$out/ironos-apps-1.0.mexi"