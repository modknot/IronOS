#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0
# Build the IronOS user runtime, ring-3 shell/desktop, bundled .apc programs,
# and the .mexi package.
set -euo pipefail

root=$(cd "$(dirname "$0")/.." && pwd)
out="$root/build/apps"
mkdir -p "$out"

common_flags=(-target x86_64-freestanding-none -O2 -fPIC -nostdlib
	-fno-builtin -Wno-unused-parameter -Wall -Wextra
	-I"$root/include" -I"$root/user/runtime" -I"$root/user/lib/io")
cc=("zig" cc "${common_flags[@]}")

compile() {
	local src="$1" obj="$2"
	"${cc[@]}" -c -o "$obj" "$root/$src"
}

link_apc() {
	local name="$1"; shift
	zig ld.lld -shared --hash-style=sysv -e _start -o "$out/$name.apc" "$@"
}

# Runtime shared by every user program.
compile user/runtime/ironos_native.c "$out/native.o"
compile user/runtime/ironos_rt.c "$out/ironos_rt.o"
compile lib/vsprintf.c "$out/vsnprintf.o"
compile user/lib/crc32.c "$out/crc32.o"

io_objs=()
for src in "$root"/user/lib/io/*.c; do
	name=$(basename "${src%.c}")
	obj="$out/io_${name//-/_}.o"
	compile "user/lib/io/$(basename "$src")" "$obj"
	io_objs+=("$obj")
done

common_objs=("$out/ironos_rt.o" "$out/vsnprintf.o" "$out/native.o" "$out/crc32.o" "${io_objs[@]}")

# init: root launcher for desktop and shell.
compile user/init/init.c "$out/init.o"
link_apc init "${common_objs[@]}" "$out/init.o"

# shell: terminal, login, commands, package manager, fetch/TLS.
shell_srcs=(
	user/shell/shell.c user/shell/shell-exec.c user/shell/shell-script.c user/shell/shell-cmds.c user/shell/shell-audio.c
	user/shell/shell-fs.c user/shell/shell-fileutil.c user/shell/shell-remote.c user/shell/shell-pkg.c user/lib/mexi.c
	user/shell/shell-mexi-create.c user/shell/shell-fetch.c
	user/shell/shell-repo.c user/shell/shell-repo-query.c user/shell/shell-net.c user/shell/shell-util.c
	user/shell/shell-priv.c user/shell/shell_compat.c
	user/lib/pkgdb.c user/lib/pkg-rollback.c user/lib/settings.c user/lib/log.c user/lib/data.c
	user/lib/tls.c user/lib/tls-cert.c user/lib/sha256.c user/lib/sha512.c
	user/lib/aes-gcm.c user/lib/ed25519.c user/lib/x25519.c user/lib/rsa.c
	user/lib/tls-roots.c
)
shell_objs=()
for src in "${shell_srcs[@]}"; do
	obj="$out/shell_${src//\//_}.o"
	compile "$src" "$obj"
	shell_objs+=("$obj")
done
link_apc sh "${common_objs[@]}" "${shell_objs[@]}"

# desktop: framebuffer compositor, windows, widgets, fonts, settings.
compile assets/fonts/fonts.S "$out/fonts.o"
desktop_srcs=(user/desktop/*.c)
desktop_objs=("$out/fonts.o")
for src in "${desktop_srcs[@]}"; do
	obj="$out/desktop_$(basename "${src%.c}").o"
	compile "$src" "$obj"
	desktop_objs+=("$obj")
done
for src in user/lib/pkgdb.c user/lib/pkg-rollback.c user/lib/settings.c user/lib/log.c user/lib/data.c user/lib/mexi.c; do
	obj="$out/desktop_${src//\//_}.o"
	compile "$src" "$obj"
	desktop_objs+=("$obj")
done
link_apc desktop "${common_objs[@]}" "${desktop_objs[@]}"

# Bundled apps (unchanged ring-3 runtime ABI).
for app in edit files procs; do
	compile "user/apps/$app.c" "$out/$app.o"
	link_apc "$app" "${common_objs[@]}" "$out/$app.o"
done
compile user/apps/vnc-des.c "$out/vnc-des.o"
compile user/apps/vnc.c "$out/vnc.o"
link_apc vnc "${common_objs[@]}" "$out/vnc-des.o" "$out/vnc.o"

cc -std=gnu11 -O2 -Wall -Wextra -o "$out/mexi-pack" "$root/tools/mexi-pack.c"
"$out/mexi-pack" pack ironos-apps 1.0 "$out/ironos-apps-1.0.mexi" \
	--app edit.apc "$out/edit.apc" \
	--app files.apc "$out/files.apc" \
	--app procs.apc "$out/procs.apc"

ls -l "$out"/*.apc "$out/ironos-apps-1.0.mexi"
