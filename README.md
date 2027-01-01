# IronOS

A 64-bit operating system in C and Rust. It boots under UEFI, gets into long
mode, brings up interrupts and a timer, manages physical memory and a small
heap, mounts FAT32 read-write, NTFS and ext2, drives xHCI, AHCI, USB storage,
Intel HDA and two network adapters, and runs a ring-3 init, shell, package
manager and graphical desktop from an embedded initramfs.

The code here does not link against another kernel. The boot path, memory
management, scheduler, file systems, network stack and drivers are all in
this tree. User programs run on the IronOS runtime layers: the kernel exposes
the syscall ABI in [`include/ironos/syscall.h`](include/ironos/syscall.h), the
native runtime in `user/runtime/ironos_native.c` is the only ring-3 code that
executes `int $0x80`, and programs call the `io_*` API in
[`include/ironos/io/`](include/ironos/io/).


## Requirements

- x86-64 machine, or QEMU (`qemu-system-x86_64`)
- `gcc` on a Unix-like build host, `zig cc` on Windows
- Rust with the `x86_64-unknown-none` target

```
rustup target add x86_64-unknown-none
```

For the UEFI build you also need `x86_64-unknown-uefi`.

## Build and run

The UEFI target is the only build target.

```
make uefi
```

`make uefi` first runs `scripts/ci-apps.sh`, which builds the ring-3 runtime,
`init.apc`, `sh.apc`, `desktop.apc`, `edit.apc`, `files.apc` and `procs.apc`,
plus the optional offline package `ironos-apps-1.0.mexi`.
`assets/initramfs/initramfs.S` embeds all six user programs into the kernel
image so they are available on every boot and fresh install.

On Windows the Makefile uses `zig` from `PATH`; point `ZIG` at your own
copy if it lives somewhere else:

```
mingw32-make ZIG=<path-to-zig.exe> uefi
```

Every C file is compiled freestanding with `-fno-stack-protector
-mno-red-zone`, and the Rust crate is built for `x86_64-unknown-uefi` and
linked into the same PE image.

Output is `build/uefi/BOOTX64.EFI` (kernel), `build/uefi/BOOTMGR.EFI`
(A/B boot manager) and `build/uefi/SETUP.EFI` (disk installer). The kernel is
also staged into `build/uefi/esp/EFI/BOOT/`:

```
qemu-system-x86_64 -machine q35 -m 256M \
  -drive if=pflash,format=raw,readonly=on,file=<edk2-x86_64-code.fd> \
  -drive file=fat:rw:build/uefi/esp,format=raw \
  -serial stdio -no-reboot
```

One PE image holds the firmware entry point, the kernel and the embedded
initramfs. The kernel contains memory management, slab, descriptor tables,
interrupts, drivers, file systems, network stack and syscall dispatch; it has
no built-in shell, command table, package database, font rasterizer or
desktop. After `ExitBootServices` and kernel initialisation it unpacks the
initramfs, starts `/bin/init.apc` as pid 1, then idles in `tty_poll_idle()`
and `hlt`. `init.apc` starts `/bin/desktop.apc` and `/bin/sh.apc`.

The entry code takes the GOP framebuffer and paints an early console with
its own 8x16 bitmap font, so nothing is printed through firmware. It reads
the memory map, calls `ExitBootServices`, hands the usable ranges to
`bootmem`, loads a GDT (far return to reload CS), installs the IDT, remaps
the PIC, starts the PIT, switches stacks and calls `uefi_kernel_main` in
`arch/x86/uefi/uefi-kernel.c`. `uefi_main.c` stays firmware-facing;
`uefi-console.c` drives the serial port and the early framebuffer.

The Rust crate is built for `x86_64-unknown-uefi` and linked into the same
PE, so the page allocator, slab, global allocator, growable string and
sysinfo formatting all run there too.

The memory-management implementation is Rust: boot-region parsing for the
UEFI memory map, physical page allocation, slab and page-backed heap
allocation, the global allocator, and kernel/process page tables. C and
assembly retain the firmware and boot entry points and call the Rust routines
through the existing C ABI. Physical allocations stay within the 64 GiB
identity-mapped RAM window; high MMIO ranges are mapped separately.

Pointers are eight bytes. In the `x86_64-uefi` target `long` is 32 bits, so
kernel service paths that return addresses or 64-bit values to ring 3 use
`u64`/`s64`. The page bitmap is sized from the usable memory map, which is
why a 6 GiB guest reports `total memory: 6093 MiB` and `Pages: 2097152` in
`free`.

## Installing and running software

Persistent storage lives on the ext2 volume mounted at `/iron`. IronOS uses its
own layout under it: `/iron/apps` holds programs, `/iron/libs` shared libraries,
`/iron/cfg` configuration and databases, `/iron/work` temporary downloads and
backups, and `/iron/users` user home directories.

Programs are x86-64 ELF64 `ET_DYN` images named `.apc`; shared libraries keep
`.so`. Package archives are named `.mexi` and begin with the 8-byte magic
`MEXI\r\n\x1a\n`. As overlord:

```
install /iron/work/libdemo.so lib
install /iron/work/demo.apc app
pkg install /iron/work/demo.mexi
pkg list
run /iron/apps/demo.apc
run demo.apc arg1 arg2
pkg remove app demo.apc
```

`install` copies a regular file into persistent `/iron/libs` or `/iron/apps`;
programs receive mode `0755`, libraries `0644`. `pkg install` unpacks a
MEXI archive, backs up replaced files under `/iron/work` and rolls back on
failure, then records package ownership in `/iron/cfg/ironos-packages.bin`.
`pkg list` reads that database; `pkg remove <name>` removes a package and its
files, `pkg remove <app|lib> <name>` removes a single file, and removing a
package that another installed package still depends on fails with `EBUSY`.
`pkg policy` prints the archive rules: only `app` and `lib` records, no
scripts or hooks, single file names without directories or dot entries, apps
`0755`, libraries `0644`, label `public_content_t`.
`pkg install <name> [version]` installs from the signed repository index and
resolves missing exact-version dependencies recursively; `pkg search [text]`,
`pkg info <name>` and `pkg upgrade` read or refresh that index. Upgrades that
would downgrade an installed package, replace a dependency another package
pins to a different version, or break an installed dependant are rejected
before any file is replaced. Installation and removal are overlord-only.

MEXI version 3 is current; version 1 and version 2 archives are still accepted.
Archives carry package name/version metadata, dependency entries and per-file
CRC32 checks for accidental corruption. There is no fixed file-count or 4 MiB
package ceiling; available filesystem space and memory remain the practical
limits. Create an archive directly in IronOS by writing a manifest
(`app <path>` or `lib <path>` on each line) and running `pkg create`:

```
echo app /iron/work/demo.apc > /iron/work/demo.manifest
echo lib /iron/libs/libdemo.so >> /iron/work/demo.manifest
pkg create demo 1.0 /iron/work/demo.manifest /iron/work/demo.mexi
pkg install /iron/work/demo.mexi
```

Repositories use Ed25519-signed metadata. `/iron/cfg/ironos-repo.bin` stores
up to four repository slots (`IPREPO02`); `pkg repo add` inserts or replaces a
slot by base URL, `pkg repo list` prints each slot with its cache state, and
`pkg repo remove <url|index>` deletes a slot and shifts the remaining cached
metadata entries into place. `pkg repo update` walks every slot, downloads
`repo.meta`, verifies the signature over the metadata with
`iron_ed25519_verify`, caches it under `/iron/cfg/`, then fetches and installs
every listed `.mexi` whose version is newer than the installed one (each
download is checked against the SHA-256 in the signed metadata). A failed or
rejected slot is reported and removed from the cache while other slots
continue; `pkg search` and `pkg install <name>` choose the best version across
all cached slots. Updates go through the same dependency-aware installer, so
metadata entry order does not matter; a corrupt or conflict-rejected upgrade
leaves the installed version and its files in place. `pkg repo add` stores the
URL text as entered, so a trailing slash is a distinct slot; `pkg repo remove`
matches the exact stored URL or the 1-based index shown by `pkg repo list`.

```
pkg repo add http://mirror.example/ironos <ed25519-public-key-hex>
pkg repo list
pkg repo update
pkg repo remove 1
```

Packages can also be fetched over HTTP or HTTPS by providing the SHA-256
digest through an independent trusted channel:

```
pkg fetch https://mirror.example/demo.mexi <trusted-sha256>
pkg install /iron/work/demo.mexi
```

The fetcher follows HTTP redirects, decodes chunked transfer encoding, and
uses the user-side TLS stack in `user/lib/tls.c` for HTTPS. It streams to
`/iron/work` and removes partial files or hash mismatches. The provided
digest must not come from the same untrusted response. Download and
installation are separate commands, and fetching never executes a package.

Applications (`.apc`) must be x86-64 ELF64 `ET_DYN` images linked with the
native runtime and the `io_*` library. The syscall ABI lives in
[`include/ironos/syscall.h`](include/ironos/syscall.h); the native runtime
declares its wrappers in [`include/ironos/native.h`](include/ironos/native.h),
and high-level programs include [`include/ironos/io/io.h`](include/ironos/io/io.h).
Syscalls enter through `int $0x80` with the call number in `rax` and arguments
in `rdi`, `rsi`, `rdx`, `r10`; four-argument calls use `ironos_syscall4()`.
The call table
is `IRONOS_SYS_EXIT` (0, exit code in `rdi`), `WRITE` (1), `GETPID` (2),
`SLEEP` (3), `TIME` (4), `UPTIME` (5), `MEM_ALLOC` (6), `FILE_OPEN` (7),
`FILE_READ` (8), `FILE_WRITE` (9), `FILE_CLOSE` (10), `FILE_SEEK` (11),
`UNLINK` (12), `MKDIR` (13), `STAT` (14), `READDIR` (15), `SPAWN` (16),
`CHDIR` (17), `GETCWD` (18), `RENAME` (19), `WAIT` (20), `REDIRECT` (21),
`RMDIR` (22), `PIPE` (23), `DUP2` (24), `MMAP` (25), `PROCS` (26), `KILL` (27)
and `CONSOLE_READ` (28). Calls 29-69 cover file-backed mapping, shared memory,
signal handlers and `sigreturn`, TTY/input/display services, authentication
and credentials, power, sysinfo, network and HDA command bridges, `SYSCTL`,
desktop services and `TRYWAIT`; the exact numbers are in
[`include/ironos/syscall.h`](include/ironos/syscall.h). Calls 4-69 return a
negative errno number on failure;
`FILE_*` handles are per-task and at most sixteen can be open, and file data
crosses the syscall boundary in 4096-byte chunks. Path arguments may be
relative to the task's cwd (`.`, `..` and repeated slashes are normalised).
`WAIT` blocks until a child spawned with `SPAWN` exits and returns its exit
code; `REDIRECT(path, flags)` sends later `WRITE` calls for that task to a
file, and `REDIRECT(NULL, 0)` restores the console. `FILE_SEEK` accepts
`SEEK_SET`, `SEEK_CUR` and `SEEK_END`; `STAT` fills a 32-byte
`struct ironos_stat`; `READDIR` returns one directory entry name per call by
index; `SPAWN` copies the path and up to 16 argv strings into kernel memory
and starts the program through the ELF loader. `RENAME` and `RMDIR` dispatch
through VFS ops and work on ramfs, ext2 and FAT32. `MEM_ALLOC` and `MMAP`
share one user heap above the stack; `MMAP` maps anonymous private pages on
demand and the process releases them on exit. The initial user stack is 16
pages (64 KiB). `PIPE` returns a connected read/write pair with a
1024-byte ring buffer; reads and writes block while full or empty, and a
closed writer gives EOF or `EPIPE`. `DUP2` duplicates a handle over another
number, while `PROCS` fills an array of `struct ironos_proc_info` and `KILL`
sends signal 0..31 to a task (signal 0 checks existence); non-overlord tasks may
only signal tasks with the same uid. A delivered signal sets exit code
`128 + signal` and wakes a sleeping task. `CONSOLE_READ` blocks for one
newline-terminated foreground input line and returns `-EINTR` when the job is
interrupted. A small no-libc
application can be built with a Zig toolchain emitting freestanding x86-64
ELF objects:

```
zig cc -target x86_64-freestanding-none -O2 -fPIC -nostdlib \
  -c -o libdemo.o demo-lib.c
zig ld.lld -shared --hash-style=sysv -soname libdemo.so \
  -o libdemo.so libdemo.o
zig cc -target x86_64-freestanding-none -O2 -fPIC -nostdlib -Iinclude \
  -c -o demo.o demo.c
zig ld.lld -shared --hash-style=sysv -e _start \
  -o demo.apc demo.o libdemo.so
```

The loader maps `PT_LOAD` segments, supports SysV ELF hashes and a limited set
of x86-64 RELA relocations, resolves `DT_NEEDED` libraries from `/iron/libs`,
and executes `ET_DYN` images only; `PT_INTERP` is rejected. Programs receive a
pointer to `struct ironos_start` (see
[`include/ironos/start.h`](include/ironos/start.h)) in `rdi`. The block carries
the magic `IRONSTAR`, version, uid/gid, page size, argument count, heap page
limit, the resolved `execfn` path and an argv array terminated by NULL; every
string lives on the program's initial stack above the block. `run <program>
[args...]` searches `/iron/apps` when the name has no slash, falls back to the
built-in `/bin` copy shipped in initramfs, and passes the remaining words as
argv[0..]. ELF files are no longer rejected based on a fixed
byte size; available memory, mapped-page capacity, and supported ELF features
still constrain executable loading.

`user/runtime/ironos_rt.c` wraps the syscalls for freestanding ring-3
programs. `user/init/init.c`, `user/shell/*` and `user/desktop/*` build
`init.apc`, `sh.apc` and `desktop.apc`; `user/lib/` holds the user-side
package database, MEXI reader/writer, settings, log, data and TLS/crypto
helpers. `user/apps/` holds three user applications built into initramfs at
`/bin`; `scripts/ci-apps.sh` builds them with `zig cc`/`ld.lld` and also packs
them into the optional offline package `ironos-apps-1.0.mexi`:

- `edit.apc <file>`: line editor with `p`, `a`, `i`, `r`, `d`, `w`, `q`/`q!`.
- `files.apc [path]`: directory browser and file commands `ls`, `cd`, `pwd`,
  `mkdir`, `touch`, `cat`, `rm`, `rmdir`, `mv`, `q`.
- `procs.apc [-w [-n N]]`: process table from `SYS_PROCS`; `-w` repeats once
  per second until Ctrl+C or `N` rounds.

`run <program> [args...] &` starts a program without waiting and prints its
pid; `kill [-2|-9|-15] <pid>` signals a task and `sleep <seconds>` pauses the
shell. A foreground program reads newline-terminated lines through
`CONSOLE_READ`; Ctrl+C prints `^C`, signals the job with signal 2, and the
shell reports `run: <name> exited with code 130`. The shell keeps the prompt
hidden until the foreground job exits and redraws it afterwards.

## CI

`.github/workflows/build.yml` runs the host tests (`make test`: Ed25519, WAL,
ext2/ramfs/auth/pkgdb) and then builds and boots the image on every push. It
needs no local QEMU, EDK2 firmware or toolchain:

- **uefi** — `make uefi` (which invokes `scripts/ci-apps.sh`) builds and
  uploads `BOOTX64.EFI`, `BOOTMGR.EFI`, `SETUP.EFI`, `init.apc`, `sh.apc`,
  `desktop.apc`, `edit.apc`, `files.apc`, `procs.apc` and
  `ironos-apps-1.0.mexi`.
- **iso** — builds `IronOS.iso` whose EFI boot file is `SETUP.EFI`, boots it
  under OVMF with a blank disk, confirms the install over the QEMU monitor,
  then boots the installed disk alone and requires `/iron` and `/disk` to
  mount.
- **install** — boots `SETUP.EFI` from a FAT boot volume with a second 256 MiB
  disk attached, requires the boot volume to be excluded from the disk list
  and installs to the remaining disk, then boots it and drives the serial
  shell through `hw`, `boottime`, FAT32 self-tests, the userspace syscall probe
  (including wait/exit code, chdir/getcwd, rename, redirect, pipe/dup2, mmap,
  procs, kill and console read), package create/install/list/info/remove,
  `pkg policy`, offline install of `/disk/ironos-apps-1.0.mexi`, interactive
  runs of `run edit.apc`, `run files.apc` (`mkdir`, `touch`, `mv`, `rm`,
  `rmdir`), `run procs.apc -w` interrupted by Ctrl+C (exit 130), single-file
  and package removal, and repository add/list/update/search/remove with a
  failed metadata refresh and unavailable search cache.
- **signed repository** — builds dependency-bearing MEXI packages with
  `tools/mexi-pack.c`, signs metadata with OpenSSL Ed25519, and drives a QEMU
  guest through signed metadata install, dependency recursion, upgrade,
  downgrade rejection, dependency-removal `EBUSY`, corrupt-upgrade rollback,
  reverse dependency conflicts, and two configured repository slots whose
  metadata merges to four entries and drops to two after removing the second
  slot.
- **power loss** — runs `tests/crash_writer.c` in QEMU, SIGKILLs the VM while
  it writes ext2 (WAL) and FAT32, reboots three times and requires clean FAT32
  self-tests plus at least one non-zero WAL rollback.
- **smoke** — after the install/repo/crash tests, the workflow runs
  `make clean; make uefi UEFI_EXTRA_CFLAGS=-DIRONOS_CI_AUTOTERM` so the
  terminal opens on boot, then runs `scripts/ci-smoke.sh`: it boots the staged
  ESP under OVMF, captures a screenshot, injects shifted symbols and keypad
  input through the QEMU monitor, and requires the exact echo on COM1. Any
  panic/#PF/#GP fails the run.
- **SMP** — `scripts/ci-smp.sh` boots the autoterm ESP with `-smp 2` and
  requires `smp: detected 2 CPU(s), 2 online` plus the per-CPU runqueue probe
  on CPU 1.
- **ACPI** — a separate build with `-DIRONOS_CI_ACPI_POWEROFF` requests `_S5`
  shutdown six seconds after userspace starts; `scripts/ci-power.sh` requires
  QEMU to exit and the serial log to contain the parsed PM1 control address.
- **SDK** — `scripts/ironos-sdk.sh self-test` compiles and packages
  `examples/hello/hello.c` without the kernel build tree.
- **docs** — `.github/workflows/docs.yml` renders README and `Documentation/`
  through `scripts/build-docs.sh` and deploys them to GitHub Pages.
- **publish-iso** — every push to `main` publishes `IronOS.iso`,
  `IronOS-bundle-<version>.zip` and `ironos-apps-1.0.mexi` as Release
  `v<version>`, taking the version from `include/ironos/version.h` and
  removing legacy run-numbered `iso-*` releases plus obsolete `IronOS-c.zip`
  assets. Installer/guest serial logs are kept as CI artefacts.

Download the artefacts under Actions, or the latest ISO and bundle from
Releases. Nothing in the build is stored in the repository.

## Boot timing and diagnostics

`boottime` prints the recorded boot stages in milliseconds since timer
initialisation (`timer`, `input`, `storage-scan`, `filesystems`, `net-hda`,
`selftests`, `sched-shell`, `desktop`); the serial log also carries the single
`boot: desktop ready at <n> ms` line. `hw` prints memory, block size, FAT32,
ext2 WAL, NTFS mount count, xHCI keyboard/mouse, HDA and network readiness.
Both are exercised by CI on QEMU.

The real B85S1/RTL8168 installation, real HDA codec tone playback and USB
hot-plug are not verified here; the QEMU checks cover the same command paths
but not those physical devices.

## Installing IronOS from the ISO

Download `IronOS.iso` (or `IronOS-bundle-<version>.zip`, which also carries
`BOOTX64.EFI`, `BOOTMGR.EFI` and `SETUP.EFI`) from the latest `v*` Release
and write the ISO to a USB stick or attach it as a CD-ROM. Boot it in UEFI
mode. The firmware starts `SETUP.EFI`:

1. It lists every writable 512-byte-sector disk (`1:`..`9:`) and waits. The
   disk or medium the installer booted from is excluded from the list.
2. Type the target disk number. Check the size, then press `Y`.
3. It writes an MBR with a 64 MiB FAT32 ESP (partition 1) and an ext2 data
   volume occupying the rest of the disk (partition 2).
4. It formats both volumes, writes `EFI/BOOT/BOOTX64.EFI` (the boot manager)
   and the kernel into both A and B slots, and writes the A/B manifest into
   the last two sectors of the ESP.
5. Remove the installation medium and boot the disk. The boot manager loads
   slot A, the kernel mounts the ext2 partition at `/iron` and the FAT32 ESP
   at `/disk`, and the first boot asks for an overlord password.

The disk needs at least 129 MiB; 128 MiB is rejected without touching the
disk. On disks larger than the 32-bit MBR sector limit, the installer caps
the ext2 partition at 2 TiB and reports the unused MiB. The install is
destructive: the selected disk's partition table and all existing partitions
are replaced.

`BOOTREQ.CFG` and `BOOTOK.BIN` are files in the ESP root. The boot manager
writes the requested slot; after the desktop starts the kernel writes the
confirmation marker. A trial slot is committed after a matching marker and
rolled back to the previous slot after two failed attempts.

## Booting from a USB stick

Firmware looks for `\EFI\BOOT\BOOTX64.EFI` on the first FAT partition, so
most machines will boot the stick without a stored boot entry.

```
powershell -ExecutionPolicy Bypass -File scripts\make-usb.ps1 -Drive E
```

Add `-Format -Force` if the stick isn't FAT32 yet. That erases the whole
drive.

Machines that ignore removable media can still take a manual entry from
their UEFI shell:

```
bcfg boot add 0 fs0:\EFI\BOOT\BOOTX64.EFI "IronOS"
```

## USB and input

PS/2 is dead on most modern boards, so the keyboard and mouse also work
over xHCI. The PCI probe records bus/device/function, the driver resets the
controller, builds the command ring, event ring and DCBAA, then runs the
usual enumeration: Enable Slot, Address Device, GET DESCRIPTOR for device,
configuration and HID report, SET_CONFIGURATION, SET_PROTOCOL (boot),
Configure Endpoint on the interrupt IN endpoint. The eight-byte boot report
goes into the same keyboard ring buffer the shell already reads.

The PS/2 path keeps shift, caps and NumLock state, swallows the E0 prefix
and Pause/Break's E1 sequence, maps keypad Enter and keypad `/` from their
E0 forms, and turns 0x47-0x53 into digits and operators while NumLock is
on. HID keycodes 0x59-0x63, 0x54-0x58 cover the same keypad block.
`keyboard_selftest()` runs at boot and prints `kbd: selftest ok` only when
every shifted symbol and every keypad character has a reachable entry.

After enumeration the driver enables the local APIC, programs one MSI-X
vector (0x40), sets IMAN.IP/IE and USBCMD.INTE, and events arrive as
interrupts instead of being polled.

QEMU setup for a USB keyboard on qemu-xhci:

```
qemu-system-x86_64 -machine q35 -m 256M -vga none -device VGA,id=vga0 \
  -device qemu-xhci,id=xhci -device usb-kbd,display=vga0,bus=xhci.0 \
  -drive if=pflash,format=raw,readonly=on,file=share/edk2-x86_64-code.fd \
  -drive file=fat:rw:build/uefi/esp,format=raw -display none \
  -serial file:build/uefi/uefi-serial.log \
  -qmp tcp:127.0.0.1:5575,server,nowait
```

`display=vga0` binds the HID input handler to the VGA console. Leave it out
and QEMU hands the keys to the PS/2 handler, where the USB keyboard will
never see them.

Three QEMU behaviours are baked into the driver. The Setup TRB has to set
the IDT bit while its parameter holds the packed eight-byte setup packet.
The interrupt endpoint context sits at index 3 so the doorbell value and
QEMU's wakeup lookup land on the same endpoint slot. And PORTSC starts at
offset 0x480 in QEMU 11.1, not at the architectural 0x400.

## Storage

`drivers/block/ahci.c` walks the HBA ports and waits for `PxSSTS.DET`
before reading `PxSIG`. Only a port already started with ST|FRE reports
0x101 for a SATA disk; read it earlier and every port looks empty. Command
issue lives in `ahci-cmd.c` with READ DMA EXT, WRITE DMA EXT and FLUSH
CACHE EXT, a 512-byte PRDT and a hand-built H2D FIS that uses SATA field
order rather than ATA port order.

FAT32 is split five ways: mount and BPB in `fat32.c`, sectors and mirrored
FATs in `fat32-io.c`, 8.3 entries in `fat32-dir.c`, long file names and alias
handling in `fat32-lfn.c`, read/write/chain rebuild in `fat32-file.c`. A write
reserves the new cluster and links it afterwards, so a power cut leaves one
lost cluster instead of a loop. `fat32-vfs.c` mounts it at `/disk`; `ls`, `cat`,
`cd`, `stat`, `touch`, `echo >`, `mkdir`, `rmdir`, `rename`, `rm`, long names
and nested directories work through the VFS, and `fatfs` runs a self-test over
all of them. FAT32 rename removes the old short and long-name slots, writes
new entries in the target directory, and updates `..` when a directory moves to
another parent.

The ext2 volume at `/iron` keeps an undo journal in its last 2048 sectors:
`fs/persist/wal.c` validates the dual header on mount, rolls back an active
record (old sector data plus flush) and clears it, and every ext2 metadata or
file write goes through that journal before the target sector is written.
`ext2_rename()` runs in one transaction, moves the directory entry and updates
the moved directory's `..` entry when its parent changes. FAT32 and NTFS
writes use direct block writes followed by `block_flush`; there is no global
WAL.

`part.c` reads the MBR (extended chain included) or a GPT, then each
partition's VBR. NTFS mounts read-only, boot partition as `/c`, data
partitions as `/d`, `/e`...

NTFS is split the same way. Three details cost the most time: the index
attribute is named `$I30`, its value offset is relative to the start of the
attribute, and both `FILE` and `INDX` blocks need the fixup pass before any
name reads back. Reads use three static 64 KiB buffers, because a 4096-byte
slab object cannot hold an MFT record plus its header.

The test disk is 256 MiB MBR with NTFS at LBA 128: `ls /d` shows
`hello.txt`, `docs/`, `big.bin` and `中文文件.txt` next to the metadata
files.

FAT32 uses a 16 MiB image on the second IDE disk:

```
qemu-system-x86_64 -machine q35 -m 256M ... \
  -drive file=fat:rw:build/uefi/esp,format=raw,if=ide,index=0 \
  -drive file=build/disk.img,format=raw,if=ide,index=1 ...
```

The boot stick has to stay on index 0, or the volume that mounts is the
wrong one.

## Network

`net/net.c` keeps a `struct netdev_ops` with one send/receive/get-MAC
triple per driver, so nothing above it talks to virtio directly.
`net-addr.c` does IPv4 and DHCP, `arp.c` the neighbour cache. `route.c`
holds eight destination-prefix entries and selects the longest mask;
`net_set_ip()` installs the local subnet and default gateway. Ethernet input
filters frames for the local MAC or broadcast, and transmit failures are
reported separately from successful packet counters.

`ipv4.c` checks the full header and emits ICMP echo; datagrams larger than
1500 bytes are split on the 8-byte boundary (1480 bytes per fragment).
`ipv4-frag.c` reassembles into four fixed slots capped at 4096 bytes, with
a 30-second timeout. `udp.c` has four bind slots and `net_udp_recv_on()`
for per-port waits. `tcp.c` advertises MSS, window scale and SACK-permitted
in SYN, parses the peer's SYN-ACK options, enforces the peer receive window
and keeps up to 16 unacknowledged segments in flight. Slow start grows the
congestion window per acknowledged byte; congestion avoidance grows it by
MSS*MSS/cwnd; three duplicate ACKs trigger fast retransmit and RTO doubles
from 1 s up to 16 s. The receive buffer is 64 KiB; `tcpstream <ip> <port>
<bytes>` opens a persistent connection, uploads a pattern and verifies the
echoed bytes. `dns.c` follows
compression pointers with a jump limit, checks the response ID/flags, skips
CNAME records, validates question type/class, and retries three times.
`dhcp.c`/`dhcp-packet.c` validate the DHCP transaction, client MAC and
IPv4 header, parse options 51/58/59, merge renewed option fields, keep the
lease duration, renew from the leased source address, and send RELEASE as a
unicast type-7 message to the leasing server.

The firewall in `net/firewall.c` is stateful. `firewall-parse.c` decodes
IPv4/IPv6 (including extension headers and non-first fragments) and TCP, UDP
and ICMP fields; `firewall-conn.c` keeps 128 connection entries with TCP
600 s, UDP 60 s and ICMP 30 s timeouts, matching forward and reverse
five-tuples. Up to 64 first-match rules match action, direction, family,
protocol, CIDR source/destination, port ranges, TCP flag mask/value, ICMP
type and conntrack state (new/established/invalid). Separate inbound and
outbound default policies are deny-able; denied packets increment counters
and go to the audit log when logging is enabled. `fw add ...`, `fw list`,
`fw del <n>`, `fw clear`, `fw policy in|out allow|deny`, `fw conn` and
`fw log on|off` drive it; the legacy `fw add deny icmp any any` syntax still
maps to a direction-any rule. Host tests live in `tests/firewall_test.c`;
`ci-install.sh` runs a deny-all policy with explicit new/established rules
over a real TCP stream and checks the conntrack table.

virtio-net is three files; its legacy split ring has to be 4096-byte
aligned or every completion disappears without a word. The receive buffer
is recycled only after the previous frame has been dispatched; handing it
back before `ip_input()`/`arp_input()` finishes lets the device overwrite a
live frame. RTL8168 is four files and only runs on real hardware, since
QEMU has no 8168 model. On the B85S1 it comes up as `RTL8168G/8111G`: the
8168G start path runs the MAC/LL share-FIFO handshake and reaches the
internal PHY through the GPHY window at `0xa400`, the MAC comes from
`MAC0_BKP` where present and `IDR0` otherwise, and transmit sets NPQ in
`TxPoll`.

DHCP is synchronous and runs after timer setup but before the timer IRQ is
unmasked, so its timeouts use the PIT channel-2 delay. Both boot paths
initialize the network stack. virtio-net keeps 10.0.2.15/24 with gateway
10.0.2.2 as a slirp fallback. The 8168 has no such default.

```
qemu-system-x86_64 ... -netdev user,id=n0 -device virtio-net-pci,netdev=n0
```

QEMU/slirp results: route lookup picks /24 over /16 over /8; a 2008-byte
ICMP echo returns after both sides fragment; DNS resolves a two-CNAME
answer; DHCP renew returns a 86400-second lease; four UDP ports receive
their own replies; TCP request and one dropped-ACK retransmission both
return the host response. A packet capture confirms DHCP RELEASE goes to
the server as message type 7, and a first-SYN drop still completes through
retransmission. The B85S1/RTL8168 path and real-link loss are untested.

## Audio

HDA is seven files: controller, MMIO, CORB/RIRB verbs, codec enumeration,
stream descriptors, PCM buffer, WAV loader. The one ordering that matters is the
command ring: a verb goes into slot `(CORBWP + 1) & 0xff`, and only then is
`CORBWP` advanced to it. Write the current slot and increment afterwards,
and the controller reads stale entries forever.

Playback walks connection lists from an output pin down to a DAC. QEMU's
`hda-duplex` gives pin 3 to DAC 2, and its output stream descriptor sits at
0x100 rather than 0x80 because four input descriptors come first. An early
build had `SD_CTL` tagged stream 0 while the codec was programmed for
stream 1, so LPIB stayed at zero.

`beep [ms]` plays a 1 kHz tone. `play <file.wav>` streams 8/16-bit PCM mono
or stereo WAV through the 16-period cyclic BDL, resampling to the controller's
fixed 48 kHz output with a nearest-frame phase accumulator. `volume [0-100]`
scales both beep and WAV samples; no argument prints the current level. Only
QEMU is verified; the Realtek codec on the B85S1 has not been exercised.

## Processes and user mode

`arch/x86/include/asm/desc.h` defines user code/data selectors (0x1b/0x23),
a 64-bit TSS descriptor at 0x28 and a 104-byte `struct tss_entry` with
`iomap_base = sizeof(tss)`, meaning no I/O bitmap. `setup.c` loads a GDT
with six live entries and one spare, builds the TSS descriptor by hand and
runs `ltr` after the IDT is installed.

That spare entry is not cosmetic. QEMU compares the descriptor end offset
with the GDT limit and raises #GP on `ltr` when the table ends exactly on
the TSS descriptor.

The syscall gate is vector 0x80, a DPL 3 interrupt gate pointing at
`isr80`. `kernel/syscall.c` dispatches calls 0-69 from
[`include/ironos/syscall.h`](include/ironos/syscall.h): process and file
calls, pipes, mmap, shared memory, signals, TTY/input/display services,
authentication and credentials, power, sysinfo, network and HDA command
bridges, desktop services and scheduler helpers.

`kernel/proc/elf.c` builds an address space with `rust_vmm_create`,
identity maps the low 1 GiB in 2 MiB pages for the kernel, loads the `.apc` and
its `/iron/libs` dependencies, maps the 16-page user stack and builds the
`IRONSTAR` startup block and argv strings on it, then hands the whole thing to
`task_create_user()`. `task_start` sets `TSS.rsp0` from the task's kernel
stack and enters ring 3 through `user_enter_task()`, which clears every
register except `rdi` (the startup block pointer) before `iretq`.

User page tables share the supervisor-only kernel direct map (PML4 slot 0)
and the high MMIO windows (slots 128..255), so `isr_common` keeps the active
CR3 for exceptions, IRQs and syscalls; ring 3 buffers are read directly after
the range is checked. `schedule()` loads `next->cr3` for a user task and
`kernel_cr3_save` for a kernel task, which also restores the right user table
after a timer IRQ preempts a blocking syscall. Network wait loops enable
interrupts around the kernel call so jiffies advance.
`SYS_EXIT` marks the task dead and the next `schedule()` reaps it, address
space included. Tasks also accumulate `cpu_ticks` while running and record
`start_ms`; `sys_procs` exposes up to 128 entries with CPU time and resident
page counts, shown by `ps` and `procs.apc`. `SYS_INPUT_INJECT` lets an overlord
task inject key and absolute-pointer events into the shared input queue
used by the desktop.

## Desktop

`init.apc` starts `/bin/desktop.apc` as pid 2 and `/bin/sh.apc` as pid 3.
The desktop opens with no windows. Ten icons sit in the left columns —
Terminal, Files, System, Clock, Network, Settings, Editor, Viewer, Packages
and Calculator — and all ten are pinned to the task bar. Calculator has
clickable buttons and accepts digits, `+ - * / . %`, Enter, Backspace and
Escape from the keyboard while it is the front window.
Click an icon; drag by the title bar; the caption minimize button hides the
window and clicking its task-bar tile restores or hides it; the close button
closes the window. Drag the bottom-right corner to resize a window; the
minimum size is 280x180 logical pixels. Keys go to the active editor when
it is front-most (Ctrl+C copies the buffer to the system clipboard, Ctrl+V
pastes) and otherwise to the terminal while it is open.

The start button opens a menu with ten app tiles plus a power tile. The
bar carries start, search, pins, network/volume and the RTC clock.

The desktop defaults to the light Fluent theme, centered task bar and a
procedural blue Bloom wallpaper. Settings opens from its icon, its task-bar
pin or the start-menu tile. The home page has eleven categories; System has
thirteen subpages; Time & language contains Date & time, Region and Language
pages plus the legacy Date and Time properties and regional format dialogs.
Time & date accepts 313 IANA time zones, 249 countries and regions, 12/24-hour
and short/long date formats, first day of week, taskbar lunar or UTC calendar
and manual date/time entry. Language switches the interface between Chinese
and English; other display languages save the preference and fall back to
English because their translation packs and glyphs are not installed.
Changes apply on click and are persisted to `/iron/cfg/settings.bin` (dual
2048-byte slots with CRC, falling back to `/disk/SETTINGS.CFG`); if no
writable disk is mounted the desktop reports the save failure and keeps the
in-memory values. The shell command `lock` covers the desktop with a
password prompt for the active account; mouse input is ignored until the
password is accepted. Without an active logged-in account `lock` refuses.

Files lists ramfs and FAT32/NTFS through VFS. Network shows adapter, MAC,
IPv4 and counters. System and Clock read allocator/framebuffer/xHCI/RTC.

A 24-bit `/disk/WALL.BMP` up to 1920x1200 is used when present; otherwise a
resolution-native gradient is generated. Theme and wallpaper changes
rebuild it.

The compositor, font rasterizer, window manager, panels and shell are all
ring-3 code in `desktop.apc` and `sh.apc`; the kernel only exposes the
framebuffer mapping, input events and display information through syscalls.
The compositor repaints at 125 Hz (8 ms gate). Native-size wallpaper is copied
with `gfx_blit_fast()`; scaled paths use 16.16 fixed-point steps instead of two
integer divisions per pixel, and scanout uses row `memcpy` rather than a
per-pixel loop. Unchanged regions stay in the scene cache; typing, the minute
clock and cursor motion repaint only their dirty rectangles, and
`draw_window()` intersects each window's paint clip with the damaged region.
Theme, language, wallpaper and accent changes invalidate the cached desktop.
`guiperf` prints full, region and cursor frame counts plus last/average
durations in microseconds.

```
qemu-system-x86_64 -machine q35 -m 256M -display gtk,grab-on-hover=on \
  -device VGA,id=vga0 -device qemu-xhci,id=xhci \
  -device usb-kbd,display=vga0,bus=xhci.0 -device usb-mouse,bus=xhci.0 \
  -drive file=fat:rw:build/uefi/esp,format=raw,if=ide,index=0 \
  -drive file=build/disk.img,format=raw,if=ide,index=1 ...
```

The monitor can drive the PS/2 mouse with `mouse_move`/`mouse_button` and
the keyboard with `sendkey`. The screenshots in `build/uefi/` came from
this configuration with `TEST.TXT` and `WALL.BMP` on the FAT32 image.

## Remote desktop

`/bin/vnc.apc` (`user/apps/vnc.c`) is an RFB 3.8/3.3 server sharing the
linear framebuffer with the desktop. It sends raw 64x32 tiles, converts
pixels when the client asks for a different 32-bit pixel format, supports
both security type None and VNC authentication (DES challenge-response,
password up to 8 characters stored in `/iron/cfg/vnc.pass`), and feeds
remote keyboard and pointer events through `SYS_INPUT_INJECT`. The shell
command is `vnc [on [port]|off|passwd <password>]`; the default port is
5900. `scripts/vnc_probe.py` in `ci-install.sh` performs a real RFB
handshake, full-frame update, key/pointer injection and reconnect. VNC
authentication transmits the challenge response without encryption, so use
it only on a trusted LAN or through a tunnel.

## Where this has actually run

- BIOSTAR B85S1, SATA MBR disk with two NTFS partitions, RTL8168 at PCI
  2:0.0. It's the only machine that exercises the 8168 driver and the
  MBR/NTFS path.
- QEMU q35 with the EDK2 firmware, 256 MiB for most tests and 6 GiB to
  check the 64-bit page bitmap.
- QEMU with qemu-xhci, a USB keyboard and mouse, `disk.img` and `WALL.BMP`
  for the desktop.

## Shell

The shell is the ring-3 program `/bin/sh.apc`; `help` lists every command.
The ones worth knowing:

```
ls    cd     cat    echo >   stat   free   uptime
cp    mv     du     mkdir    rm     touch  sync   df
date  vmm    slab   disk     fatls  fatcat fatput
net   ping   ping6  dns      dns6   route  fw     dhcp
tcp   tcpstream  udp  hda    beep   volume play   vnc
clip  audit  boottime  hw   pkg    run    user   kill
sleep  guiperf  reboot  poweroff
```

Paths, directories, `..` and redirection all go through the VFS.

## Layout

```
arch/x86/        UEFI entry, descriptor tables, TSS, interrupt entry, SMP, PIC
kernel/          printk, panic, timer, syscall dispatch, initramfs unpack
kernel/input.c   input event queue and TTY line discipline bridge
kernel/display.c framebuffer mapping and display info for ring 3
kernel/sched/    preemptive round-robin scheduler, per-CPU queues
kernel/proc/     user address space, ELF loader, shared memory, signals
kernel/authsys.c authentication and credential syscall bridge
kernel/net_svc.c network syscall bridge
kernel/sysinfo.c sysinfo formatting for the userland system panel
drivers/tty/     TTY layer, framebuffer console and job control hooks
drivers/         ACPI, serial, RTC, PS/2 keyboard/mouse, xHCI, AHCI, HDA, virtio-net, RTL8168
fs/              VFS and ramfs; FAT32, NTFS and ext2 split by layer
net/             net core, ARP, DHCP, IPv4/IPv6, fragments, routes, UDP, TCP, DNS, firewall
security/        authentication core
user/runtime/    native runtime; only ring-3 code issuing int 0x80
user/lib/io/     IronOS io_* library (fs, process, console, auth, net, gui)
user/init/       /bin/init.apc launcher
user/shell/      /bin/sh.apc commands, package manager, repository, fetch
user/desktop/    /bin/desktop.apc compositor, windows, panels, fonts, wallpaper
user/lib/        user-side pkgdb, mexi, settings, log, data, TLS/crypto helpers
user/apps/       built-in edit.apc, files.apc, procs.apc, vnc.apc
assets/initramfs/ assembles the embedded built-in .apc payload
lib/             freestanding string and formatting
rust/kernel/     page and slab allocator, VMM, global allocator, string
include/         kernel headers, syscall ABI, native runtime and io API headers
scripts/         CI and build helper scripts
```

## Implementation notes

Physical memory is a 64-bit page bitmap sized from the firmware map and
carved from the top of the highest usable region, so there is no compile-
time page limit. The allocator and the slab are Rust, exported through the
C ABI; C keeps only the boot-time region collector in `mm/bootmem.c`.
`rust/kernel/src/vmm.rs` builds 4-level tables and runs a self-test at boot
that prints `vmm self-test: OK`.

## Contributing

Public patch archive: <https://modknot.github.io/IronOS/archive/>

Patches are sent by email. See [CONTRIBUTING.md](CONTRIBUTING.md) for SMTP
setup, sign-off, patch checks, maintainer lookup, and `git am` instructions.

## License

GPL-2.0, see `LICENSES/GPL-2.0`.
