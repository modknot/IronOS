#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0
# Install from a FAT boot volume while a second disk is present, boot the
# installed disk, then drive the guest shell over the serial console.
set -euo pipefail

root=$(cd "$(dirname "$0")/.." && pwd)
out="$root/build/ci-install"
iso_out="$root/build/iso"
setup="$root/build/uefi/SETUP.EFI"
disk="$out/target.img"
www="$out/www"

[ -f "$setup" ] || { echo "install: missing $setup"; exit 1; }
mkdir -p "$out/bootdir/EFI/BOOT" "$www"
cp "$setup" "$out/bootdir/EFI/BOOT/BOOTX64.EFI"
rm -f "$disk"
truncate -s 256M "$disk"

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
[ -n "$fw" ] || { echo "install: no UEFI firmware found"; exit 1; }

fw_args() {
	local vars="$1"

	printf '%s\0' -drive "if=pflash,format=raw,readonly=on,file=$fw"
	if [ -f "${IRONOS_OVMF_VARS:-/usr/share/OVMF/OVMF_VARS_4M.fd}" ] && [ "${fw#*4M}" != "$fw" ]; then
		cp "${IRONOS_OVMF_VARS:-/usr/share/OVMF/OVMF_VARS_4M.fd}" "$vars"
		printf '%s\0' -drive "if=pflash,format=raw,file=$vars"
	fi
}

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

send_monitor_key() {
	local port="$1" key="$2"

	(
		exec 3<>"/dev/tcp/127.0.0.1/$port"
		sleep 0.3
		printf 'sendkey %s\n' "$key" >&3
		sleep 0.3
	)
}

wait_pid_gone() {
	local pid="$1"

	kill "$pid" 2>/dev/null || true
	wait "$pid" 2>/dev/null || true
}

# --- installer with a FAT boot volume and a separate target disk ---
install_log="$out/install-serial.log"
rm -f "$install_log"
mapfile -d '' pflash < <(fw_args "$out/vars-install.fd")
qemu-system-x86_64 -machine q35 -m 512M -display none -no-reboot \
	-serial "file:$install_log" \
	-monitor "tcp:127.0.0.1:4460,server=on,wait=off" \
	"${pflash[@]}" \
	-drive "file=fat:rw:$out/bootdir,format=raw,if=ide,index=0" \
	-drive "file=$disk,format=raw,file.locking=off,if=ide,index=1" &
pid=$!
trap 'kill "$pid" 2>/dev/null || true' EXIT

if ! wait_for "$install_log" "Select target disk" 60; then
	echo "install: installer did not reach disk prompt"
	tail -30 "$install_log" || true
	exit 1
fi
if grep -aq "(too small)" "$install_log"; then
	echo "install: boot volume leaked into the disk list"
	sed -n '/Disks:/,/Select target disk/p' "$install_log"
	exit 1
fi
send_monitor_key 4460 1
if ! wait_for "$install_log" "WILL BE ERASED" 15; then
	echo "install: installer did not ask for confirmation"
	tail -30 "$install_log" || true
	exit 1
fi
send_monitor_key 4460 y
if ! wait_for "$install_log" "SETUP completed" 120; then
	echo "install: installer did not complete"
	tail -40 "$install_log" || true
	exit 1
fi
wait_pid_gone "$pid"
trap - EXIT
if grep -qi "panic\|#PF\|#GP\|SETUP failed\|SETUP: " "$install_log"; then
	echo "install: fault in installer log"
	grep -in "panic\|#PF\|#GP\|SETUP failed\|SETUP: " "$install_log" | head -20
	exit 1
fi
echo "install: boot-medium exclusion ok"

# Put the bundled app package on the installed FAT32 ESP (/disk) for offline install.
apps_pkg="$root/build/apps/ironos-apps-1.0.mexi"
[ -f "$apps_pkg" ] || { echo "install: missing $apps_pkg"; exit 1; }
mcopy -i "$disk@@$((2048 * 512))" "$apps_pkg" ::/ironos-apps-1.0.mexi

# --- build the userspace syscall probe and serve it over HTTP ---
zig cc -target x86_64-freestanding-none -O2 -fPIC -nostdlib -I"$root/include" \
	-c -o "$out/sysprobe.o" "$root/tests/syscall_probe.c"
zig cc -target x86_64-freestanding-none -O2 -fPIC -nostdlib -I"$root/include" \
	-c -o "$out/sysprobe_util.o" "$root/tests/syscall_probe_util.c"
zig cc -target x86_64-freestanding-none -O2 -fPIC -nostdlib -I"$root/include" \
	-c -o "$out/native.o" "$root/user/runtime/ironos_native.c"
zig ld.lld -shared --hash-style=sysv -e _start -o "$www/sysprobe.mexi" \
	"$out/sysprobe.o" "$out/sysprobe_util.o" "$out/native.o"
zig objcopy --strip-all "$www/sysprobe.mexi" "$out/sysprobe.stripped.mexi"
mv "$out/sysprobe.stripped.mexi" "$www/sysprobe.mexi"
sha=$(sha256sum "$www/sysprobe.mexi" | cut -d' ' -f1)

# --- build the POSIX runtime probe against the same native ABI ---
rm -f "$out/posix/"*.o "$out/posixprobe_objs/"*.o "$out"/posix_probe*.o
mkdir -p "$out/posix" "$out/posixprobe_objs"
for src in "$root/user/runtime/ironos_native.c" "$root"/user/lib/posix/*.c; do
	obj="$out/posix/$(basename "$src" .c).o"
	zig cc -target x86_64-freestanding-none -O2 -fPIC -nostdlib -fno-builtin \
		-I"$root/include" -I"$root/include/posix" -c -o "$obj" "$src" || exit 1
done
for src in "$root"/tests/posix_probe*.c; do
	obj="$out/posixprobe_objs/$(basename "$src" .c).o"
	zig cc -target x86_64-freestanding-none -O2 -fPIC -nostdlib -fno-builtin \
		-I"$root/include" -I"$root/include/posix" -c -o "$obj" "$src" || exit 1
done
zig ld.lld -shared --hash-style=sysv -e _start -o "$www/posixprobe.mexi" \
	"$out/posixprobe_objs/"*.o "$out/posix/"*.o
zig objcopy --strip-all "$www/posixprobe.mexi" "$out/posixprobe.stripped.mexi"
mv "$out/posixprobe.stripped.mexi" "$www/posixprobe.mexi"
psha=$(sha256sum "$www/posixprobe.mexi" | cut -d' ' -f1)

# --- build libc++ runtime and the C++ userspace probe ---
bash "$root/scripts/build-libcxx.sh" "$out/libcxx" > "$out/libcxx-build.log" 2>&1 || {
	tail -40 "$out/libcxx-build.log"
	exit 1
}
zlib=$("$(command -v zig)" env | python3 -c 'import json,sys; print(json.load(sys.stdin)["lib_dir"])')
zig c++ -std=c++20 -target x86_64-freestanding-none -O1 -fPIC \
	-fno-exceptions -fno-rtti -nostdlib -nostdlib++ \
	-I"$zlib/libcxx/include" -I"$zlib/libcxxabi/include" \
	-I"$root/include" -I"$root/include/posix" \
	-D_LIBCPP_HAS_THREAD_API_PTHREAD -D_LIBCPP_DISABLE_AVAILABILITY \
	-D_LIBCPP_HARDENING_MODE=_LIBCPP_HARDENING_MODE_NONE \
	-D_LIBCPP_PSTL_CPU_BACKEND_SERIAL -D_LIBCPP_PROVIDES_DEFAULT_RUNE_TABLE \
	-c -o "$out/cxxprobe.o" "$root/tests/cxx_probe.cpp" || exit 1
zig ld.lld -shared --hash-style=sysv --no-undefined -e _start \
	-o "$www/cxxprobe.mexi" "$out/cxxprobe.o" "$out/posix/"*.o \
	"$out/libcxx/libironos-cxx.a" || exit 1
zig objcopy --strip-all "$www/cxxprobe.mexi" "$out/cxxprobe.stripped.mexi"
mv "$out/cxxprobe.stripped.mexi" "$www/cxxprobe.mexi"
csha=$(sha256sum "$www/cxxprobe.mexi" | cut -d' ' -f1)

# --- test shared objects for the userland dynamic loader ---
mkdir -p "$out/dl"
zig cc -target x86_64-freestanding-none -O2 -fPIC -nostdlib -fno-builtin \
	-I"$root/include" -I"$root/include/posix" \
	-c -o "$out/dl/dlprobe_dep.o" "$root/tests/dlprobe_dep.c"
zig ld.lld -shared --hash-style=sysv -soname libdlprobe_dep.mexi \
	-o "$www/libdlprobe_dep.mexi" "$out/dl/dlprobe_dep.o"
dsha=$(sha256sum "$www/libdlprobe_dep.mexi" | cut -d' ' -f1)
zig cc -target x86_64-freestanding-none -O2 -fPIC -nostdlib -fno-builtin \
	-I"$root/include" -I"$root/include/posix" \
	-c -o "$out/dl/dlprobe_lib.o" "$root/tests/dlprobe_lib.c"
zig ld.lld -shared --hash-style=sysv -soname libdlprobe.mexi \
	-L"$www" --no-as-needed -l:libdlprobe_dep.mexi \
	-o "$www/libdlprobe.mexi" "$out/dl/dlprobe_lib.o"
lsha=$(sha256sum "$www/libdlprobe.mexi" | cut -d' ' -f1)
busybox httpd -f -p 8010 -h "$www" &
http_pid=$!
python3 - 8020 <<'PY' &
import socket, sys, threading
srv = socket.socket()
srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
srv.bind(("127.0.0.1", int(sys.argv[1])))
srv.listen(8)
def echo(conn):
    try:
        while True:
            data = conn.recv(4096)
            if not data:
                break
            conn.sendall(data)
    finally:
        conn.close()
while True:
    conn, _ = srv.accept()
    threading.Thread(target=echo, args=(conn,), daemon=True).start()
PY
echo_pid=$!
python3 - 8021 <<'PY' &
import socket, sys
srv = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
srv.bind(("127.0.0.1", int(sys.argv[1])))
while True:
    data, addr = srv.recvfrom(4096)
    srv.sendto(data, addr)
PY
udp_pid=$!
sleep 0.3
if ! kill -0 "$echo_pid" 2>/dev/null || ! kill -0 "$udp_pid" 2>/dev/null; then
	echo "install: echo server failed to start"
	exit 1
fi
trap 'kill "$udp_pid" "$echo_pid" "$http_pid" "$pid" 2>/dev/null || true' EXIT

# --- boot the installed disk and drive the guest shell ---
ser_port=4561
mapfile -d '' pflash < <(fw_args "$out/vars-boot.fd")
qemu-system-x86_64 -machine q35 -m 512M -cpu qemu64,+rdrand -display none -no-reboot \
	-serial "tcp:127.0.0.1:$ser_port,server=on,wait=off" \
	"${pflash[@]}" \
	-drive "file=$disk,format=raw,file.locking=off,if=ide,index=0" \
	-netdev user,id=n0,hostfwd=tcp:127.0.0.1:18082-:18082,hostfwd=tcp:127.0.0.1:15900-:5900 \
	-device virtio-net-pci,netdev=n0 &
pid=$!

sleep 1
for _ in $(seq 1 50); do
	if exec 3<>"/dev/tcp/127.0.0.1/$ser_port" 2>/dev/null; then
		break
	fi
	sleep 0.2
done
# A dedicated reader drains the socket without timeout races; the bash
# side only writes commands and re-reads the append-only capture file.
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
trap 'kill "$rx_pid" "$udp_pid" "$echo_pid" "$http_pid" "$pid" 2>/dev/null || true' EXIT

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
		echo "guest: command failed: $cmd (want $pattern)"
		tail -20 "$out/guest-serial.log" || true
		exit 1
	fi
	echo "guest: ok $cmd"
}

expect() {
	local pattern="$1" tries="$2"

	if ! wait_pattern "$pattern" "$tries"; then
		echo "guest: timed out waiting for $pattern"
		tail -20 "$out/guest-serial.log" || true
		exit 1
	fi
}

expect "first boot: set overlord password" 180
send_line ironos123
expect "confirm overlord password" 60
send_line ironos123
expect "login name:" 120
send_line overlord
expect "password:" 60
send_line ironos123
expect "welcome, overlord" 120
expect "ironos:/ #" 60
for app in init sh desktop edit files procs vnc; do
	if [[ "$buf" != *"initramfs: /bin/$app.apc "* ]]; then
		echo "guest: built-in /bin/$app.apc missing from initramfs log"
		exit 1
	fi
done
echo "guest: ok built-in initramfs programs"

guest_cmd 'mkdir /iron/work' 'ironos:/ #' 20
guest_cmd 'hw' 'hw: block' 20
guest_cmd 'boottime' 'desktop' 20
guest_cmd 'fatfs' 'fatfs: PASS' 60
guest_cmd 'persist' 'persist: fat32 mounted, wal ready' 20
guest_cmd "pkg fetch http://10.0.2.2:8010/sysprobe.mexi $sha" 'downloaded and SHA-256 verified' 90
guest_cmd 'chmod 0755 /iron/work/sysprobe.mexi' 'ironos:/ #' 20
guest_cmd 'run /iron/work/sysprobe.mexi' 'sysprobe: PASS' 40
if [[ "$buf" != *"sysprobe: child ok"* ]]; then
	expect "sysprobe: child ok" 20
fi
echo "guest: ok sysprobe child"
pump
pos=${#buf}
send_line 'run /iron/work/sysprobe.mexi netserver2'
expect 'sysprobe: netserver2 listening' 20
if ! python3 - 18082 <<'PY'
import socket, sys
s = socket.create_connection(("127.0.0.1", int(sys.argv[1])), timeout=5)
s.sendall(b"hello")
data = b""
while len(data) < 5:
    part = s.recv(5 - len(data))
    if not part:
        break
    data += part
s.close()
sys.exit(0 if data == b"world" else 1)
PY
then
	echo "guest: TCP server client failed"
	exit 1
fi
expect 'sysprobe: netserver2 ok' 30
echo "guest: ok TCP listen/accept echo"
guest_cmd 'vnc on 5900' 'vnc: started on port 5900' 20
if ! python3 "$root/scripts/vnc_probe.py" 15900; then
	echo "guest: VNC probe failed"
	tail -30 "$out/guest-serial.log" || true
	exit 1
fi
guest_cmd 'vnc' 'vnc: running' 20
guest_cmd 'vnc off' 'vnc: stopped' 20
guest_cmd 'vnc passwd test1234' 'vnc: password saved' 20
echo "guest: ok VNC remote desktop"
guest_cmd "pkg fetch http://10.0.2.2:8010/libdlprobe_dep.mexi $dsha" 'downloaded and SHA-256 verified' 90
guest_cmd 'install /iron/work/libdlprobe_dep.mexi lib' 'installed libdlprobe_dep.mexi to /iron/libs/libdlprobe_dep.mexi' 40
guest_cmd "pkg fetch http://10.0.2.2:8010/libdlprobe.mexi $lsha" 'downloaded and SHA-256 verified' 90
guest_cmd 'install /iron/work/libdlprobe.mexi lib' 'installed libdlprobe.mexi to /iron/libs/libdlprobe.mexi' 40
guest_cmd "pkg fetch http://10.0.2.2:8010/posixprobe.mexi $psha" 'downloaded and SHA-256 verified' 90
guest_cmd 'chmod 0755 /iron/work/posixprobe.mexi' 'ironos:/ #' 20
guest_cmd 'run /iron/work/posixprobe.mexi' 'posix_probe: PASS' 60
if [[ "$buf" != *"posix_probe: PASS"* ]]; then
	expect 'posix_probe: PASS' 20
fi
echo "guest: ok POSIX runtime probe"
guest_cmd "pkg fetch http://10.0.2.2:8010/cxxprobe.mexi $csha" 'downloaded and SHA-256 verified' 120
guest_cmd 'chmod 0755 /iron/work/cxxprobe.mexi' 'ironos:/ #' 20
guest_cmd 'run /iron/work/cxxprobe.mexi' 'cxx_probe: PASS' 90
if [[ "$buf" != *"cxx_probe: PASS"* ]]; then
	expect 'cxx_probe: PASS' 30
fi
echo "guest: ok libc++ userspace probe"
guest_cmd 'echo app /iron/work/sysprobe.mexi > /iron/work/m.manifest' 'ironos:/ #' 20
guest_cmd 'pkg create sysprobe 1.0 /iron/work/m.manifest /iron/work/probe.mexi' \
	'created package sysprobe 1.0' 40
guest_cmd 'pkg install /iron/work/probe.mexi' 'installed package sysprobe 1.0' 40
guest_cmd 'pkg list' 'sysprobe 1.0' 20
guest_cmd 'pkg info sysprobe' 'package: sysprobe 1.0' 20
guest_cmd 'pkg remove sysprobe' 'removed package sysprobe' 20
guest_cmd 'guiperf' 'gui perf: full=' 20
guest_cmd 'pkg policy' 'no scripts or hooks' 20
guest_cmd 'run procs.apc' 'procs: ' 30
guest_cmd 'pkg install /disk/ironos-apps-1.0.mexi' 'installed package ironos-apps 1.0' 60
guest_cmd 'pkg list' 'ironos-apps 1.0' 20
guest_cmd 'df' 'ironfs' 20
guest_cmd 'mkdir /iron/work/dutest' 'ironos:/ #' 20
guest_cmd 'echo alpha > /iron/work/dutest/a.txt' 'ironos:/ #' 20
guest_cmd 'cp /iron/work/dutest/a.txt /iron/work/dutest/b.txt' 'cp: ' 20
guest_cmd 'mv /iron/work/dutest/b.txt /iron/work/dutest/c.txt' 'mv: ' 20
guest_cmd 'cat /iron/work/dutest/c.txt' 'alpha' 20
guest_cmd 'du /iron/work/dutest' 'KiB' 20
guest_cmd 'mkdir /iron/work/dutest/sub' 'ironos:/ #' 20
guest_cmd 'cp -r /iron/work/dutest /iron/work/dutest2' 'cp: ' 20
guest_cmd 'cat /iron/work/dutest2/c.txt' 'alpha' 20
guest_cmd 'sync' 'sync: all pending writes flushed' 20
guest_cmd 'clip set hello iron' 'clipboard: 10 bytes' 20
guest_cmd 'clip' 'hello iron' 20
guest_cmd 'clip clear' 'clipboard cleared' 20
guest_cmd 'audit' 'audit #' 20
guest_cmd 'fw add deny icmp any any' 'deny proto icmp' 20
guest_cmd 'fw list' '1 rules' 20
guest_cmd 'fw clear' '0 rules' 20
guest_cmd 'dns6' 'usage: dns6' 20
guest_cmd 'tcpstream 10.0.2.2 8020 20000' 'tcpstream: 20000 bytes echoed' 80
guest_cmd 'fw policy in deny' 'in=deny' 20
guest_cmd 'fw policy out deny' 'out=deny' 20
guest_cmd 'fw clear' '0 rules' 20
guest_cmd 'fw add allow out tcp any any 10.0.2.2 8020 state new' '1 rules' 20
guest_cmd 'fw add allow out tcp any any any any state established' '2 rules' 20
guest_cmd 'fw add allow in tcp any any any any state established' '3 rules' 20
guest_cmd 'tcpstream 10.0.2.2 8020 20000' 'tcpstream: 20000 bytes echoed' 80
guest_cmd 'fw conn' 'connections: 1' 20
guest_cmd 'fw add deny out tcp any any 10.0.2.2 8020 flags syn' '4 rules' 20
guest_cmd 'fw list' 'state new' 20
guest_cmd 'fw del 4' '3 rules' 20
guest_cmd 'fw log on' 'firewall log: on' 20
guest_cmd 'fw log off' 'firewall log: off' 20
guest_cmd 'fw policy in allow' 'in=allow' 20
guest_cmd 'fw policy out allow' 'out=allow' 20
guest_cmd 'fw clear' '0 rules' 20

send_line 'run edit.apc /iron/work/note.txt'
expect "edit> " 30
send_line 'a hello ironos'
expect "edit> " 20
send_line 'a second line'
expect "edit> " 20
send_line 'w'
expect "edit: wrote" 20
expect "edit> " 20
send_line 'q'
expect "edit: bye" 20
expect "ironos:/ #" 30
guest_cmd 'cat /iron/work/note.txt' 'hello ironos' 20

send_line 'run edit.apc /iron/work/note.txt'
expect "edit> " 30
send_line 'y 1'
expect "edit: copied 12 bytes" 20
expect "edit> " 20
send_line 'v 3'
expect "edit> " 20
send_line 'p'
expect "hello ironos" 20
expect "edit> " 20
send_line 'q!'
expect "edit: bye" 20
expect "ironos:/ #" 30

send_line 'run files.apc /iron/work'
expect "files> " 30
send_line 'mkdir fmdir'
expect "files> " 20
send_line 'ls'
expect "fmdir/" 20
expect "files> " 20
send_line 'cd fmdir'
expect "files> " 20
send_line 'pwd'
expect "/iron/work/fmdir" 20
expect "files> " 20
send_line 'touch a.txt'
expect "files: touched" 20
expect "files> " 20
send_line 'mv a.txt b.txt'
expect "files: renamed" 20
expect "files> " 20
send_line 'rm b.txt'
expect "files: removed" 20
expect "files> " 20
send_line 'cd ..'
expect "files> " 20
send_line 'rmdir fmdir'
expect "files: removed directory" 20
expect "files> " 20
send_line 'q'
expect "files: bye" 20
expect "ironos:/ #" 30

guest_cmd 'run procs.apc' 'procs: ' 30
if [[ "$buf" != *"procs.apc"* ]]; then
	echo "guest: procs output missing procs.apc"
		exit 1
fi
guest_cmd 'run procs.apc -w' 'procs: ' 30
printf '\003' >&3
expect "^C" 20
expect "run: procs.apc exited with code 130" 20
expect "ironos:/ #" 30
guest_cmd 'run procs.apc &' 'started in background (pid' 20
expect "ironos:/ #" 20
guest_cmd 'sleep 1' 'ironos:/ #' 20
guest_cmd 'kill 999' 'kill: ' 20

guest_cmd 'rm /iron/apps/edit.apc' 'ironos:/ #' 20
guest_cmd 'pkg remove app files.apc' 'removed /iron/apps/files.apc' 20
guest_cmd 'pkg remove ironos-apps' 'removed package ironos-apps' 60
guest_cmd 'pkg list' 'no packages' 20
guest_cmd 'pkg repo add http://10.0.2.2:8010 0000000000000000000000000000000000000000000000000000000000000000' \
	'repository configured' 20
guest_cmd 'pkg repo list' '10.0.2.2:8010' 20
guest_cmd 'pkg repo update' 'pkg: download rejected or failed' 40
guest_cmd 'pkg search' 'repository metadata unavailable' 20
guest_cmd 'pkg repo remove 1' 'repository removed' 20
guest_cmd 'pkg repo list' 'not configured' 20

exec 3<&-
wait_pid_gone "$pid"
kill "$udp_pid" "$http_pid" "$echo_pid" "$rx_pid" 2>/dev/null || true
wait "$udp_pid" 2>/dev/null || true
wait "$http_pid" 2>/dev/null || true
wait "$echo_pid" 2>/dev/null || true
wait "$rx_pid" 2>/dev/null || true
trap - EXIT

if grep -qi "panic\|#PF\|#GP" "$out/guest-serial.log"; then
	echo "guest: fault in serial log"
	exit 1
fi
echo "install: guest selftest ok"
