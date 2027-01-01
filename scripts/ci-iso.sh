#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0
set -euo pipefail

root=$(cd "$(dirname "$0")/.." && pwd)
out="$root/build/iso"
iso="$out/IronOS.iso"
setup="$root/build/uefi/SETUP.EFI"
disk="$out/target.img"
mon_port=4477

[ -f "$setup" ] || { echo "iso: missing $setup"; exit 1; }
rm -rf "$out"
mkdir -p "$out/root/EFI/BOOT" "$out/esp/EFI/BOOT"

cp "$setup" "$out/root/EFI/BOOT/BOOTX64.EFI"
cp "$setup" "$out/root/SETUP.EFI"
cp "$setup" "$out/esp/EFI/BOOT/BOOTX64.EFI"
cp "$setup" "$out/esp/SETUP.EFI"
cp "$root/LICENSE" "$out/root/LICENSE" 2>/dev/null || true

esp_bytes=$(( $(stat -c%s "$setup") * 2 + 16 * 1024 * 1024 ))
truncate -s "$esp_bytes" "$out/esp.img"
mkfs.vfat -F 16 -n IRONOS_ESP "$out/esp.img" >/dev/null
mmd -i "$out/esp.img" ::/EFI ::/EFI/BOOT
mcopy -i "$out/esp.img" "$out/esp/EFI/BOOT/BOOTX64.EFI" ::/EFI/BOOT/BOOTX64.EFI
mcopy -i "$out/esp.img" "$out/esp/SETUP.EFI" ::/SETUP.EFI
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

fw_args() {
	local vars="$1"

	printf '%s\0' -drive "if=pflash,format=raw,readonly=on,file=$fw"
	if [ -f /usr/share/OVMF/OVMF_VARS_4M.fd ] && [ "${fw#*4M}" != "$fw" ]; then
		cp /usr/share/OVMF/OVMF_VARS_4M.fd "$vars"
		printf '%s\0' -drive "if=pflash,format=raw,file=$vars"
	fi
}

mapfile -d '' pflash < <(fw_args "$out/vars-setup.fd")
truncate -s 256M "$disk"

log="$out/serial.log"
qemu-system-x86_64 -machine q35 -m 512M -display none -no-reboot \
	-serial "file:$log" \
	-monitor "tcp:127.0.0.1:$mon_port,server=on,wait=off" \
	"${pflash[@]}" \
	-cdrom "$iso" \
	-drive "file=$disk,format=raw,file.locking=off,if=ide,index=0" &
pid=$!
trap 'kill "$pid" 2>/dev/null || true' EXIT

wait_for() {
	local file="$1" pattern="$2" tries="$3"
	for _ in $(seq 1 "$tries"); do
		if grep -q "$pattern" "$file" 2>/dev/null; then
			return 0
		fi
		sleep 1
	done
	return 1
}

sendkey() {
	(
		exec 3<>"/dev/tcp/127.0.0.1/$mon_port"
		sleep 0.3
		printf 'sendkey %s\n' "$1" >&3
		sleep 0.3
	)
}

if ! wait_for "$log" "Select target disk" 40; then
	echo "iso: installer did not reach disk prompt"
	tail -30 "$log" || true
	exit 1
fi
sendkey 1
if ! wait_for "$log" "WILL BE ERASED" 15; then
	echo "iso: installer did not ask for confirmation"
	tail -30 "$log" || true
	exit 1
fi
sendkey y
if ! wait_for "$log" "SETUP completed" 90; then
	echo "iso: installer did not complete"
	tail -40 "$log" || true
	exit 1
fi
kill "$pid" 2>/dev/null || true
wait "$pid" 2>/dev/null || true
trap - EXIT

if grep -qi "panic\|#PF\|#GP\|SETUP failed" "$log"; then
	echo "iso: fault in installer log"
	grep -in "panic\|#PF\|#GP\|SETUP failed" "$log" | head -20
	exit 1
fi

mapfile -d '' pflash < <(fw_args "$out/vars-boot.fd")
boot_log="$out/boot-serial.log"
qemu-system-x86_64 -machine q35 -m 512M -display none -no-reboot \
	-serial "file:$boot_log" \
	"${pflash[@]}" \
	-drive "file=$disk,format=raw,file.locking=off,if=ide,index=0" &
pid=$!
trap 'kill "$pid" 2>/dev/null || true' EXIT

if ! wait_for "$boot_log" "ext2: mounted partition 2 at /iron" 40; then
	echo "iso: installed disk did not mount /iron"
	tail -40 "$boot_log" || true
	exit 1
fi
if ! wait_for "$boot_log" "fat32: mounted at /disk" 10; then
	echo "iso: installed disk did not mount /disk"
	tail -40 "$boot_log" || true
	exit 1
fi
kill "$pid" 2>/dev/null || true
wait "$pid" 2>/dev/null || true
trap - EXIT

if grep -qi "panic\|#PF\|#GP" "$boot_log"; then
	echo "iso: fault in installed boot log"
	grep -in "panic\|#PF\|#GP" "$boot_log" | head -20
	exit 1
fi
echo "iso: ok $iso"