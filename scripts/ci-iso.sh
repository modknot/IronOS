#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0
set -euo pipefail

root=$(cd "$(dirname "$0")/.." && pwd)
out="$root/build/iso"
iso="$out/IronOS.iso"
boot="$root/build/uefi/esp/EFI/BOOT/BOOTX64.EFI"

[ -f "$boot" ] || { echo "iso: missing $boot"; exit 1; }
rm -rf "$out"
mkdir -p "$out/root/EFI/BOOT" "$out/esp/EFI/BOOT"

cp "$boot" "$out/root/EFI/BOOT/BOOTX64.EFI"
cp "$boot" "$out/esp/EFI/BOOT/BOOTX64.EFI"
if [ -f "$root/build/uefi/SETUP.EFI" ]; then
	cp "$root/build/uefi/SETUP.EFI" "$out/root/SETUP.EFI"
	cp "$root/build/uefi/SETUP.EFI" "$out/esp/SETUP.EFI"
fi
cp "$root/LICENSE" "$out/root/LICENSE" 2>/dev/null || true

truncate -s 16M "$out/esp.img"
mkfs.vfat -F 16 -n IRONOS_ESP "$out/esp.img" >/dev/null
mmd -i "$out/esp.img" ::/EFI ::/EFI/BOOT
mcopy -i "$out/esp.img" "$out/esp/EFI/BOOT/BOOTX64.EFI" ::/EFI/BOOT/BOOTX64.EFI
if [ -f "$out/esp/SETUP.EFI" ]; then
	mcopy -i "$out/esp.img" "$out/esp/SETUP.EFI" ::/SETUP.EFI
fi
cp "$out/esp.img" "$out/root/EFI/BOOT/EFI.IMG"

xorriso -as mkisofs -R -J -V "IRONOS" \
	-e EFI/BOOT/EFI.IMG -no-emul-boot \
	-isohybrid-gpt-basdat \
	-o "$iso" "$out/root"
xorriso -indev "$iso" -report_el_torito plain 2>&1 | tail -12 || true

fw=""
for f in /usr/share/qemu/edk2-x86_64-code.fd \
         /usr/share/OVMF/OVMF_CODE.fd \
         /usr/share/OVMF/OVMF_CODE_4M.fd; do
	if [ -f "$f" ]; then
		fw="$f"
		break
	fi
done
[ -n "$fw" ] || { echo "iso: no UEFI firmware found"; exit 1; }

log="$out/serial.log"
args=(
	-machine q35 -m 256M -display none -no-reboot
	-serial "file:$log"
	-drive "if=pflash,format=raw,readonly=on,file=$fw"
)
if [ -f /usr/share/OVMF/OVMF_VARS_4M.fd ] && [ "${fw#*4M}" != "$fw" ]; then
	cp /usr/share/OVMF/OVMF_VARS_4M.fd "$out/vars.fd"
	args+=(-drive "if=pflash,format=raw,file=$out/vars.fd")
fi
args+=(-cdrom "$iso")

qemu-system-x86_64 "${args[@]}" &
pid=$!
trap 'kill "$pid" 2>/dev/null || true' EXIT
sleep 16
kill "$pid" 2>/dev/null || true
wait "$pid" 2>/dev/null || true
trap - EXIT

if ! grep -q "IronOS UEFI: entry" "$log"; then
	echo "iso: ISO did not boot"
	tail -30 "$log" || true
	exit 1
fi
if grep -qi "panic\|#PF\|#GP" "$log"; then
	echo "iso: fault in serial log"
	grep -in "panic\|#PF\|#GP" "$log" | head -20
	exit 1
fi
echo "iso: ok $iso"