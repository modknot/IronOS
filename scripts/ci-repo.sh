#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0
# Signed repository end-to-end: dependency recursion, upgrade, downgrade and
# conflict rejection, corrupt upgrade preserving the installed version.
set -euo pipefail

root=$(cd "$(dirname "$0")/.." && pwd)
out="$root/build/ci-repo"
src_disk="$root/build/ci-install/target.img"
www="$out/www"

[ -f "$src_disk" ] || { echo "repo: missing installed image $src_disk"; exit 1; }
mkdir -p "$out" "$www/pkgs/depdemo/1.0" "$www/pkgs/depdemo/2.0" \
	"$www/pkgs/appdemo/1.0" "$www/pkgs/appdemo/2.0" "$www/pkgs/appdemo/3.0"
disk="$out/disk.img"
cp -f "$src_disk" "$disk"

fw="${IRONOS_OVMF_CODE:-}"
[ -n "$fw" ] || for f in /usr/share/qemu/edk2-x86_64-code.fd \
         /usr/share/OVMF/OVMF_CODE.fd \
         /usr/share/OVMF/OVMF_CODE_4M.fd; do
	if [ -f "$f" ]; then
		fw="$f"
		break
	fi
done
[ -n "$fw" ] || { echo "repo: no UEFI firmware found"; exit 1; }

fw_args() {
	local vars="$1"

	printf '%s\0' -drive "if=pflash,format=raw,readonly=on,file=$fw"
	vars_src="${IRONOS_OVMF_VARS:-/usr/share/OVMF/OVMF_VARS_4M.fd}"
	if [ -f "$vars_src" ] && [ "${fw#*4M}" != "$fw" ]; then
		cp "$vars_src" "$vars"
		printf '%s\0' -drive "if=pflash,format=raw,file=$vars"
	fi
}

build_apc() {
	local src="$1" dst="$2"
	shift 2

	zig cc -target x86_64-freestanding-none -O2 -fPIC -nostdlib \
		-I"$root/include" "$@" -c -o "$out/$dst.o" "$root/$src"
	zig ld.lld -shared --hash-style=sysv -e _start -o "$out/$dst" \
		"$out/$dst.o" "$out/native.o"
}

zig cc -target x86_64-freestanding-none -O2 -fPIC -nostdlib \
	-I"$root/include" -c -o "$out/native.o" "$root/user/runtime/ironos_native.c"

build_apc tests/repo_dep.c depdemo.apc
build_apc tests/repo_app.c appdemo-1.apc -DREPO_VERSION=1
build_apc tests/repo_app.c appdemo-2.apc -DREPO_VERSION=2

zig cc -std=gnu11 -O2 -Wall -Wextra -o "$out/mexi-pack" "$root/tools/mexi-pack.c"

"$out/mexi-pack" pack depdemo 1.0 "$www/pkgs/depdemo/1.0/depdemo.mexi" \
	--app depdemo.apc "$out/depdemo.apc"
"$out/mexi-pack" pack depdemo 2.0 "$www/pkgs/depdemo/2.0/depdemo.mexi" \
	--app depdemo.apc "$out/depdemo.apc"
"$out/mexi-pack" pack appdemo 1.0 "$www/pkgs/appdemo/1.0/appdemo.mexi" \
	--app appdemo.apc "$out/appdemo-1.apc" --dep depdemo 1.0
"$out/mexi-pack" pack appdemo 2.0 "$www/pkgs/appdemo/2.0/appdemo.mexi" \
	--app appdemo.apc "$out/appdemo-2.apc" --dep depdemo 1.0
"$out/mexi-pack" pack appdemo 3.0 "$www/pkgs/appdemo/3.0/appdemo.mexi" \
	--app appdemo.apc "$out/appdemo-2.apc" --dep depdemo 1.0
# Header and records stay intact; only the payload checksum stops matching.
printf '\0' | dd of="$www/pkgs/appdemo/3.0/appdemo.mexi" bs=1 seek=316 \
	count=1 conv=notrunc status=none

openssl genpkey -algorithm ED25519 -out "$out/repo.key"
pub=$(openssl pkey -in "$out/repo.key" -pubout -outform DER | tail -c 32 | \
	od -An -tx1 -v | tr -d ' \n')
[ "${#pub}" -eq 64 ] || { echo "repo: bad public key length ${#pub}"; exit 1; }

make_meta() {
	local name="$1"
	shift
	local raw="$out/$name.raw" sig="$out/$name.sig"
	local args=()

	while [ "$#" -gt 0 ]; do
		args+=("$1" "$2" "$(sha256sum "$www/$3" | cut -d' ' -f1)" "$3")
		shift 3
	done
	"$out/mexi-pack" meta "$raw" "${args[@]}"
	openssl pkeyutl -sign -rawin -inkey "$out/repo.key" -in "$raw" -out "$sig"
	cat "$raw" "$sig" > "$www/repo.meta"
}

make_meta v1 appdemo 1.0 pkgs/appdemo/1.0/appdemo.mexi \
	depdemo 1.0 pkgs/depdemo/1.0/depdemo.mexi
make_meta v2 appdemo 2.0 pkgs/appdemo/2.0/appdemo.mexi \
	depdemo 1.0 pkgs/depdemo/1.0/depdemo.mexi
make_meta v3 appdemo 1.0 pkgs/appdemo/1.0/appdemo.mexi \
	depdemo 1.0 pkgs/depdemo/1.0/depdemo.mexi
make_meta v4 appdemo 3.0 pkgs/appdemo/3.0/appdemo.mexi \
	depdemo 1.0 pkgs/depdemo/1.0/depdemo.mexi
make_meta v5 depdemo 2.0 pkgs/depdemo/2.0/depdemo.mexi \
	appdemo 2.0 pkgs/appdemo/2.0/appdemo.mexi
cat "$out/v1.raw" "$out/v1.sig" > "$www/repo.meta"

busybox httpd -f -p 8010 -h "$www" &
http_pid=$!
trap '[ -n "${pid:-}" ] && kill "$pid" 2>/dev/null || true; [ -n "${http_pid:-}" ] && kill "$http_pid" 2>/dev/null || true' EXIT

ser_port=4562
mapfile -d '' pflash < <(fw_args "$out/vars-boot.fd")
qemu-system-x86_64 -machine q35 -m 512M -cpu qemu64,+rdrand -display none -no-reboot \
	-serial "tcp:127.0.0.1:$ser_port,server=on,wait=off" \
	"${pflash[@]}" \
	-drive "file=$disk,format=raw,file.locking=off,if=ide,index=0" \
	-netdev user,id=n0 -device virtio-net-pci,netdev=n0 &
pid=$!

sleep 1
for _ in $(seq 1 50); do
	if exec 3<>"/dev/tcp/127.0.0.1/$ser_port" 2>/dev/null; then
		break
	fi
	sleep 0.2
done
: > "$out/guest-serial.log"
python3 - "$out/guest-serial.log" 3<&3 <<'PY' &
import os, sys
fd = os.open(sys.argv[1], os.O_WRONLY | os.O_TRUNC)
while True:
    chunk = os.read(3, 4096)
    if not chunk:
        break
    os.write(fd, chunk)
PY
rx_pid=$!
trap 'kill "$pid" "$http_pid" "$rx_pid" 2>/dev/null || true' EXIT

buf=""
pos=0

pump() {
	buf=$(cat "$out/guest-serial.log" 2>/dev/null || true)
}

wait_pattern() {
	local pattern="$1" tries="$2" end=$((SECONDS + tries))
	local rest prefix

	while [ "$SECONDS" -lt "$end" ]; do
		pump
		rest="${buf:pos}"
		if [[ "$rest" == *"$pattern"* ]]; then
			prefix="${rest%%"$pattern"*}"
			pos=$((pos + ${#prefix} + ${#pattern}))
			return 0
		fi
	done
	return 1
}

send_line() {
	printf '%s\r' "$1" >&3
}

guest_cmd() {
	local cmd="$1" pattern="$2" tries="${3:-30}"

	pump
	pos=${#buf}
	send_line "$cmd"
	if ! wait_pattern "$pattern" "$tries"; then
		echo "repo: command failed: $cmd (want $pattern)"
		tail -25 "$out/guest-serial.log" || true
		exit 1
	fi
	echo "repo: ok $cmd"
}

expect() {
	local pattern="$1" tries="$2"

	if ! wait_pattern "$pattern" "$tries"; then
		echo "repo: timed out waiting for $pattern"
		tail -25 "$out/guest-serial.log" || true
		exit 1
	fi
}

expect "login name:" 180
send_line overlord
expect "password:" 60
send_line ironos123
expect "welcome, overlord" 120
expect "ironos:/ #" 60

guest_cmd "pkg repo add http://10.0.2.2:8010 $pub" 'repository configured' 20
guest_cmd "pkg repo add http://10.0.2.2:8010/ $pub" 'repository configured (2 configured)' 20
guest_cmd 'pkg repo list' '2: http://10.0.2.2:8010/' 20
guest_cmd 'pkg repo update' 'pkg: repository update complete (4 entries)' 90
guest_cmd 'pkg repo remove 2' 'repository removed' 20
guest_cmd 'pkg repo update' 'pkg: repository update complete (2 entries)' 90
guest_cmd 'pkg list' 'depdemo 1.0' 20
guest_cmd 'pkg list' 'appdemo 1.0' 20
guest_cmd 'pkg info appdemo' 'depends depdemo 1.0' 20
guest_cmd 'run appdemo.apc' 'repoapp: version 1' 40
guest_cmd 'run depdemo.apc' 'repodep: ready' 40
guest_cmd 'pkg remove depdemo' 'pkg: cannot remove depdemo (-16)' 20

cat "$out/v2.raw" "$out/v2.sig" > "$www/repo.meta"
guest_cmd 'pkg repo update' 'pkg: repository update complete (2 entries)' 90
guest_cmd 'pkg info appdemo' 'package: appdemo 2.0' 20
guest_cmd 'run appdemo.apc' 'repoapp: version 2' 40

cat "$out/v3.raw" "$out/v3.sig" > "$www/repo.meta"
guest_cmd 'pkg repo update' 'pkg: repository update complete (2 entries)' 60
guest_cmd 'pkg install appdemo 1.0' 'refusing downgrade' 60
guest_cmd 'pkg info appdemo' 'package: appdemo 2.0' 20

cat "$out/v4.raw" "$out/v4.sig" > "$www/repo.meta"
guest_cmd 'pkg repo update' 'pkg: repository update incomplete' 60
guest_cmd 'pkg info appdemo' 'package: appdemo 2.0' 20
guest_cmd 'run appdemo.apc' 'repoapp: version 2' 40

cat "$out/v5.raw" "$out/v5.sig" > "$www/repo.meta"
guest_cmd 'pkg repo update' 'pkg: repository update incomplete' 60
if [[ "$buf" != *"dependency conflict: appdemo 2.0 requires depdemo 1.0"* ]]; then
	expect "dependency conflict: appdemo 2.0 requires depdemo 1.0" 20
fi
guest_cmd 'pkg info depdemo' 'package: depdemo 1.0' 20
guest_cmd 'run appdemo.apc' 'repoapp: version 2' 40

exec 3<&-
kill "$pid" 2>/dev/null || true
wait "$pid" 2>/dev/null || true
kill "$rx_pid" "$http_pid" 2>/dev/null || true
wait "$rx_pid" 2>/dev/null || true
wait "$http_pid" 2>/dev/null || true
trap - EXIT

if grep -qi "panic\|#PF\|#GP" "$out/guest-serial.log"; then
	echo "repo: fault in serial log"
	exit 1
fi
echo "repo: signed repository e2e ok"