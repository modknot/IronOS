#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0
# Boot an image built with -DIRONOS_CI_ACPI_POWEROFF and require QEMU to exit
# after the kernel requests ACPI S5 shutdown.
set -euo pipefail

root=$(cd "$(dirname "$0")/.." && pwd)
out="$root/build/ci-power"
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
[ -n "$fw" ] || { echo "ci-power: no UEFI firmware found"; exit 1; }
vars=""
case "$fw" in
*4M*)
	cp "${IRONOS_OVMF_VARS:-/usr/share/OVMF/OVMF_VARS_4M.fd}" "$out/vars.fd"
	vars="$out/vars.fd"
	;;
esac
esp="$root/build/uefi/esp"
[ -f "$esp/EFI/BOOT/BOOTX64.EFI" ] || { echo "ci-power: esp not staged"; exit 1; }
log="$out/serial.log"
rm -f "$log"
args=(
	-machine q35 -m 256M -display none -no-reboot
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

exited=0
for _ in $(seq 1 35); do
	if ! kill -0 "$pid" 2>/dev/null; then
		exited=1
		break
	fi
	sleep 1
done
if [ "$exited" -ne 1 ]; then
	echo "ci-power: guest did not power off"
	tail -30 "$log" || true
	exit 1
fi
wait "$pid" 2>/dev/null || true
trap - EXIT

if ! grep -aq "acpi: .*pm1a" "$log"; then
	echo "ci-power: ACPI tables not reported"
	tail -30 "$log" || true
	exit 1
fi
if ! grep -aq "ci: requesting ACPI poweroff" "$log"; then
	echo "ci-power: poweroff request missing"
	tail -30 "$log" || true
	exit 1
fi
if grep -aq "panic\|#PF\|#GP" "$log"; then
	echo "ci-power: fault in serial log"
	exit 1
fi
echo "ci-power: ACPI poweroff exited QEMU"
