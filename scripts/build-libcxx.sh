#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
out=${1:-"$root/build/libcxx"}
zig_bin=${ZIG:-zig}
lib_dir=$("$zig_bin" env | python3 -c 'import json,sys; print(json.load(sys.stdin)["lib_dir"])')
cxx_src="$lib_dir/libcxx/src"
abi_src="$lib_dir/libcxxabi/src"

mkdir -p "$out/obj"
rm -f "$out/libironos-cxx.a"
common=(
	-std=c++20 -target x86_64-freestanding-none -O1 -fPIC
	-fno-exceptions -fno-rtti -nostdlib -nostdlib++
	-I"$lib_dir/libcxx/include" -I"$lib_dir/libcxxabi/include"
	-I"$root/include" -I"$root/include/posix" -I"$cxx_src"
	-D_LIBCPP_HAS_THREAD_API_PTHREAD
	-D_LIBCPP_DISABLE_AVAILABILITY
	-D_LIBCPP_HARDENING_MODE=_LIBCPP_HARDENING_MODE_NONE
	-D_LIBCPP_PSTL_CPU_BACKEND_SERIAL
	-D_LIBCPP_PROVIDES_DEFAULT_RUNE_TABLE
	-D_LIBCPP_BUILDING_LIBRARY
	-DLIBCXX_BUILDING_LIBCXXABI
)

jobs_file="$out/jobs.txt"
: > "$jobs_file"
for src in "$cxx_src"/*.cpp "$cxx_src"/filesystem/*.cpp; do
	base=$(basename "$src" .cpp)
	echo "$src|$out/obj/libcxx_$base.o" >> "$jobs_file"
done
for src in "$abi_src"/*.cpp; do
	base=$(basename "$src" .cpp)
	case "$base" in
	cxa_personality|private_typeinfo|cxa_noexception) continue ;;
	esac
	echo "$src|$out/obj/abi_$base.o" >> "$jobs_file"
done

export common_marker=1
compile_one() {
	local src=$1 obj=$2
	"$zig_bin" c++ "${common[@]}" -c "$src" -o "$obj"
}
export -f compile_one
export zig_bin
export common
# bash cannot export arrays; write flags to a response file
printf '%s\n' "${common[@]}" > "$out/cxxflags.rsp"
export cxxflags_rsp="$out/cxxflags.rsp"
compile_one() {
	local src=$1 obj=$2
	mapfile -t args < "$cxxflags_rsp"
	"$zig_bin" c++ "${args[@]}" -c "$src" -o "$obj"
}
export -f compile_one
tr '|' '\n' < "$jobs_file" | xargs -P"$(nproc)" -n2 bash -c 'compile_one "$0" "$1"'
"$zig_bin" ar rcs "$out/libironos-cxx.a" "$out/obj"/*.o
echo "libcxx: built $out/libironos-cxx.a"
