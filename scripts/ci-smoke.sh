#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0
# Boot the CI image, screenshot the desktop, inject every shifted symbol and
# the numeric keypad, then verify the echo on the serial console.
set -euo pipefail

root=$(cd "$(dirname "$0")/.." && pwd)
out="$root/build/ci"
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
[ -n "$fw" ] || { echo "ci: no UEFI firmware found"; exit 1; }
echo "ci: firmware $fw"

vars=""
case "$fw" in
*4M*)
	if [ -f /usr/share/OVMF/OVMF_VARS_4M.fd ]; then
		cp "${IRONOS_OVMF_VARS:-/usr/share/OVMF/OVMF_VARS_4M.fd}" "$out/vars.fd"
		vars="$out/vars.fd"
	fi
	;;
esac

esp="$root/build/uefi/esp"
[ -f "$esp/EFI/BOOT/BOOTX64.EFI" ] || { echo "ci: esp not staged"; exit 1; }

log="$out/serial.log"
shot="$out/desktop.ppm"
rm -f "$log" "$shot" "$out/desktop.png"

args=(
	-machine q35 -m 256M -display none -no-reboot
	-serial "file:$log"
	-monitor "tcp:127.0.0.1:4455,server=on,wait=off"
	-drive "if=pflash,format=raw,readonly=on,file=$fw"
)
if [ -n "$vars" ]; then
	args+=(-drive "if=pflash,format=raw,file=$vars")
fi
args+=(-drive "file=fat:rw:$esp,format=raw,if=ide,index=0")

qemu-system-x86_64 "${args[@]}" &
pid=$!
trap 'kill "$pid" 2>/dev/null || true' EXIT

sleep 14

if ! exec 3<>/dev/tcp/127.0.0.1/4455; then
	echo "ci: monitor not reachable"
	if [ -f "$log" ]; then
		tail -20 "$log"
	fi
	exit 1
fi

printf 'screendump %s\n' "$shot" >&3
sleep 1

keys=(
	shift-1 shift-2 shift-3 shift-4 shift-5
	shift-6 shift-7 shift-8 shift-9 shift-0
	shift-minus shift-equal
	shift-bracket_left shift-bracket_right
	shift-backslash
	shift-semicolon shift-apostrophe
	shift-comma shift-dot shift-slash
	shift-grave_accent
	kp_1 kp_2 kp_3 kp_4 kp_5 kp_6 kp_7 kp_8 kp_9 kp_0
	kp_add kp_subtract kp_multiply kp_divide kp_decimal
	ret
)

for k in "${keys[@]}"; do
	printf 'sendkey %s\n' "$k" >&3
	sleep 0.2
done

sleep 1
exec 3<&-
sleep 1

kill "$pid" 2>/dev/null || true
wait "$pid" 2>/dev/null || true
trap - EXIT

fail=0
check() {
	if grep -q "$1" "$log"; then
		echo "ci: ok  $1"
	else
		echo "ci: MISS $1"
		fail=1
	fi
}

check "IronOS UEFI: entry"
check "gfx: back="
check "kbd: selftest ok"
check "IronOS secure shell"

want='!@#$%^&*()_+{}|:"<>?~1234567890+-*/.'
if grep -Fq "$want" "$log"; then
	echo "ci: ok  key echo"
else
	echo "ci: MISS key echo"
	tr -d '\r' < "$log" | tail -12
	fail=1
fi

if grep -qi "panic\|#PF\|#GP" "$log"; then
	echo "ci: fault in serial log"
	grep -in "panic\|#PF\|#GP" "$log" | head -20
	fail=1
fi

if [ -f "$shot" ]; then
	if command -v convert >/dev/null 2>&1; then
		convert "$shot" "$out/desktop.png" || cp "$shot" "$out/desktop.png"
	else
		cp "$shot" "$out/desktop.png"
	fi
fi

exit "$fail"
