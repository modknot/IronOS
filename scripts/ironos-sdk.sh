#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0
# One-command IronOS user application SDK and image entry point.
set -euo pipefail

root=$(cd "$(dirname "$0")/.." && pwd)
zig_bin=${ZIG:-zig}
if ! command -v "$zig_bin" >/dev/null 2>&1; then
	for candidate in "$root/../pylib/ziglang/zig" /opt/zig/zig; do
		if [ -x "$candidate" ]; then
			zig_bin="$candidate"
			break
		fi
	done
fi

require_zig() {
   command -v "$zig_bin" >/dev/null 2>&1 || {
		echo "ironos-sdk: zig not found; install Zig 0.13 or set ZIG" >&2
		exit 1
	}
}

compile_obj() {
	local src="$1" obj="$2"

	if [ -f "$obj" ] && [ "$obj" -nt "$src" ]; then
		return
	fi
	mkdir -p "$(dirname "$obj")"
	"$zig_bin" cc -target x86_64-freestanding-none -O2 -fPIC -nostdlib \
		-fno-builtin -Wno-unused-parameter -Wall -Wextra \
		-I"$root/include" -I"$root/user/runtime" -I"$root/user/lib/io" \
		-c -o "$obj" "$src"
}

build_app() {
	local src="$1" out="$2" package="${3:-}"
	local name work objs=() o

	require_zig
	[ -f "$src" ] || { echo "ironos-sdk: source missing: $src" >&2; exit 1; }
	name=$(basename "$out" .apc)
	work=${IRONOS_SDK_OBJ:-"$root/build/sdk-obj"}
	mkdir -p "$(dirname "$out")" "$work"

	compile_obj "$root/user/runtime/ironos_native.c" "$work/native.o"
	compile_obj "$root/user/runtime/ironos_rt.c" "$work/ironos_rt.o"
	compile_obj "$root/lib/vsprintf.c" "$work/vsnprintf.o"
	compile_obj "$root/user/lib/crc32.c" "$work/crc32.o"
	objs+=("$work/ironos_rt.o" "$work/vsnprintf.o" "$work/native.o" "$work/crc32.o")
	for item in "$root"/user/lib/io/*.c; do
		o="$work/io_$(basename "${item%.c}" | tr - _).o"
		compile_obj "$item" "$o"
		objs+=("$o")
	done
	o="$work/app_$(echo "$src" | tr '/. ' '___').o"
	compile_obj "$src" "$o"
	"$zig_bin" ld.lld -shared --hash-style=sysv -e _start -o "$out" \
		"${objs[@]}" "$o"
	echo "ironos-sdk: built $out"
	if [ "$package" = "--package" ]; then
		local packer="$root/build/apps/mexi-pack"
		if [ ! -x "$packer" ]; then
			mkdir -p "$(dirname "$packer")"
			cc -std=gnu11 -O2 -Wall -Wextra -o "$packer" \
				"$root/tools/mexi-pack.c"
		fi
		"$packer" pack "$name" 1.0 "${out%.apc}.mexi" \
			--app "$(basename "$out")" "$out"
		echo "ironos-sdk: packaged ${out%.apc}.mexi"
	fi
}

case "${1:-}" in
build)
	[ $# -ge 3 ] || {
		echo "usage: $0 build <source.c> <out.apc> [--package]" >&2
		exit 2
	}
	build_app "$2" "$3" "${4:-}"
	;;
image)
	require_zig
	(cd "$root" && make uefi)
	if command -v xorriso >/dev/null 2>&1; then
		bash "$root/scripts/ci-iso.sh"
	else
		echo "ironos-sdk: UEFI image built; xorriso missing for ISO packaging" >&2
	fi
	;;
self-test)
	tmp=$(mktemp -d)
	trap 'rm -rf "$tmp"' EXIT
	build_app "$root/examples/hello/hello.c" "$tmp/hello.apc" --package
	[ -s "$tmp/hello.apc" ] && [ -s "$tmp/hello.mexi" ]
	;;
*)
	echo "usage: $0 build <source.c> <out.apc> [--package] | image | self-test" >&2
	exit 2
	;;
esac
