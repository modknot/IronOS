#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0
# Power-loss regression: run a writer that hammers ext2 (WAL) and FAT32,
# SIGKILL QEMU mid-write, reboot and verify journal recovery and FAT32.
set -euo pipefail

root=$(cd "$(dirname "$0")/.." && pwd)
out="$root/build/ci-crash"
disk="$root/build/ci-install/target.img"
www="$out/www"

[ -f "$disk" ] || { echo "crash: missing installed image $disk"; exit 1; }
mkdir -p "$out" "$www"

fw=""
for f in /usr/share/qemu/edk2-x86_64-code.fd \
         /usr/share/OVMF/OVMF_CODE.fd \
         /usr/share/OVMF/OVMF_CODE_4M.fd; do
	if [ -f "$f" ]; then
		fw="$f"
		break
	fi
done
[ -n "$fw" ] || { echo "crash: no UEFI firmware found"; exit 1; }

fw_args() {
	local vars="$1"

	printf '%s\0' -drive "if=pflash,format=raw,readonly=on,file=$fw"
	if [ -f /usr/share/OVMF/OVMF_VARS_4M.fd ] && [ "${fw#*4M}" != "$fw" ]; then
		cp /usr/share/OVMF/OVMF_VARS_4M.fd "$vars"
		printf '%s\0' -drive "if=pflash,format=raw,file=$vars"
	fi
}

zig cc -target x86_64-freestanding-none -O2 -fPIC -nostdlib \
	-I"$root/include" -c -o "$out/crash_writer.o" "$root/tests/crash_writer.c"
zig cc -target x86_64-freestanding-none -O2 -fPIC -nostdlib \
	-I"$root/include" -c -o "$out/native.o" "$root/user/runtime/ironos_native.c"
zig ld.lld -shared --hash-style=sysv -e _start \
	-o "$www/crash.mexi" "$out/crash_writer.o" "$out/native.o"
sha=$(sha256sum "$www/crash.mexi" | cut -d' ' -f1)

busybox httpd -f -p 8011 -h "$www" &
http_pid=$!
pid=""
trap '[ -n "${pid:-}" ] && kill "$pid" 2>/dev/null || true; [ -n "${http_pid:-}" ] && kill "$http_pid" 2>/dev/null || true' EXIT

buf=""
pos=0

pump() {
	local ch

	while IFS= read -r -t 0.05 -n 1 -u 3 ch; do
		buf+="$ch"
	done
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

expect() {
	local pattern="$1" tries="$2"

	if ! wait_pattern "$pattern" "$tries"; then
		printf '%s\n' "$buf" > "$out/serial.log"
		echo "crash: timed out waiting for $pattern"
		tail -25 "$out/serial.log" || true
		exit 1
	fi
}

guest_cmd() {
	local cmd="$1" pattern="$2" tries="${3:-30}"

	pump
	pos=${#buf}
	send_line "$cmd"
	if ! wait_pattern "$pattern" "$tries"; then
		printf '%s\n' "$buf" > "$out/serial.log"
		echo "crash: command failed: $cmd (want $pattern)"
		tail -25 "$out/serial.log" || true
		exit 1
	fi
	echo "crash: ok $cmd"
}

boot_cycle() {
	local cycle="$1"
	local port=$((4570 + cycle))
	local pflash

	mapfile -d '' pflash < <(fw_args "$out/vars${cycle}.fd")
	qemu-system-x86_64 -machine q35 -m 512M -cpu qemu64,+rdrand -display none -no-reboot \
		-serial "tcp:127.0.0.1:$port,server=on,wait=off" \
		"${pflash[@]}" \
		-drive "file=$disk,format=raw,file.locking=off,if=ide,index=0" \
		-netdev user,id=n0 -device virtio-net-pci,netdev=n0 &
	pid=$!
	buf=""
	pos=0
	sleep 1
	for _ in $(seq 1 50); do
		if exec 3<>"/dev/tcp/127.0.0.1/$port" 2>/dev/null; then
			break
		fi
		sleep 0.2
	done
	expect "login name:" 180
	send_line overlord
	expect "password:" 60
	send_line ironos123
	expect "welcome, overlord" 120
	expect "ironos:/ #" 60
}

recovered=0
for cycle in 1 2 3 4 5 6 7 8; do
	boot_cycle "$cycle"
	guest_cmd 'persist' 'wal ready' 20
	guest_cmd 'fatfs' 'fatfs: PASS' 60
	if [ "$cycle" -eq 1 ]; then
		guest_cmd 'rm /iron/work/crash.mexi' 'ironos:/ #' 20 || true
		guest_cmd "pkg fetch http://10.0.2.2:8011/crash.mexi $sha" \
			'downloaded and SHA-256 verified' 90
		guest_cmd 'chmod 0755 /iron/work/crash.mexi' 'ironos:/ #' 20
	fi
	if printf '%s\n' "$buf" | grep -Eq "recovered [1-9]"; then
		printf '%s\n' "$buf" > "$out/boot${cycle}.log"
		recovered=1
		echo "crash: cycle $cycle recovered WAL records:"
		printf '%s\n' "$buf" | grep -E "wal: rolled back|persist:" | tail -10
		kill "$pid" 2>/dev/null || true
		wait "$pid" 2>/dev/null || true
		pid=""
		exec 3<&-
		break
	fi
	guest_cmd 'run /iron/work/crash.mexi' 'crash: ext2' 30
	if [[ "$buf" == *"crash: FAIL"* ]]; then
		echo "crash: writer failed in cycle $cycle"
		printf '%s\n' "$buf" > "$out/serial.log"
		exit 1
	fi
	ms=$((230 + cycle * 170))
	sleep "$((ms / 1000)).$(printf '%03d' $((ms % 1000)))"
	pump
	kill -9 "$pid" 2>/dev/null || true
	wait "$pid" 2>/dev/null || true
	pid=""
	exec 3<&-
	printf '%s\n' "$buf" > "$out/boot${cycle}.log"
	if grep -qi "panic\|#PF\|#GP" "$out/boot${cycle}.log"; then
		echo "crash: fault before power cut in cycle $cycle"
		exit 1
	fi
	echo "crash: cycle $cycle killed mid-write"
done

if [ "$recovered" -ne 1 ]; then
	echo "crash: no cycle observed a non-zero WAL rollback"
	grep -E "persist:" "$out/boot"*.log || true
	exit 1
fi

cat "$out"/boot*.log > "$out/serial.log"
kill "$http_pid" 2>/dev/null || true
wait "$http_pid" 2>/dev/null || true
trap - EXIT
echo "crash: power-loss regression ok"