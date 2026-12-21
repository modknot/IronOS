#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0
# Boot the autoterm image with two vCPUs and require AP bring-up plus the
# per-CPU runqueue probe to complete without faults.
set -euo pipefail

root=$(cd "$(dirname "$0")/.." && pwd)
out="$root/build/ci-smp"
mkdir -p "$out"

fw="${IRONOS_OVMF_CODE:-}"
if [ -z "$fw" ]; then
	for f in /usr/share/qemu/edk2-x86_64-code.fd \
	         /usr/share/OVMF/OVMF_CODE.fd \
	         /usr/share/OVMF/OVMF_CODE_4M.fd; do
		if [ -f "$f" ]; then
			fw="$f"
			break
		fi
	done
fi
[ -n "$fw" ] || { echo "ci-smp: no UEFI firmware found"; exit 1; }
vars=""
case "$fw" in
*4M*)
	cp "${IRONOS_OVMF_VARS:-/usr/share/OVMF/OVMF_VARS_4M.fd}" "$out/vars.fd"
	vars="$out/vars.fd"
	;;
esac
esp="$root/build/uefi/esp"
[ -f "$esp/EFI/BOOT/BOOTX64.EFI" ] || { echo "ci-smp: esp not staged"; exit 1; }
log="$out/serial.log"
rm -f "$log"
args=(
	-machine q35 -m 256M -smp 2 -display none -no-reboot
	-serial "file:$log"
	-drive "if=pflash,format=raw,readonly=on,file=$fw"
)
if [ -n "$vars" ]; then
	args+=(-drive "if=pflash,format=raw,file=$vars")
fi
args+=(-drive "file=fat:rw:$esp,format=raw,if=ide,index=0")

qemu-system-x86_64 "${args[@]}" &
pid=$!
trap 'kill "$pid" 2>/dev/null || true' EXIT
sleep 16
kill "$pid" 2>/dev/null || true
wait "$pid" 2>/dev/null || true
trap - EXIT

fail=0
if grep -aq "detected 2 CPU(s)" "$log" && grep -aq "smp: 2 CPU(s) online" "$log"; then
	echo "ci-smp: ok  two CPUs online"
else
	echo "ci-smp: MISS two CPUs online"
	fail=1
fi
if grep -aq "per-cpu runqueue ok, worker cpu 1" "$log"; then
	echo "ci-smp: ok  AP scheduled kernel worker"
else
	echo "ci-smp: MISS AP worker probe"
	grep -a "smp:" "$log" || true
	fail=1
fi
if grep -aq "panic\|#PF\|#GP" "$log"; then
	echo "ci-smp: fault in serial log"
	fail=1
fi
if [ "$fail" -ne 0 ]; then
	tail -30 "$log" || true
fi
exit "$fail"
