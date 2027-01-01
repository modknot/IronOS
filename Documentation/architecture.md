# Notes on the IronOS design

Companion to the README. The README says how to build and run it; this
file says why the pieces are shaped this way and what went wrong.

## Boot path

`arch/x86/boot/header.S` is a 32-bit entry stub. The Multiboot header puts
the image at 1 MiB. The stub clears BSS, stashes the Multiboot magic and the
info pointer, builds PML4 / PDPT / PD with 512 two-megabyte entries over
0..1 GiB, turns on PAE, sets EFER.LME, loads CR3, enables paging and far
jumps into 64-bit mode, where the data segments get reloaded, a fresh stack
is set and `kernel_main(magic, info)` is called.

The UEFI path is a different story and lives in `arch/x86/uefi`.

## UEFI installer and boot slots

`SETUP.EFI` embeds `BOOTMGR.EFI` and `BOOTX64.EFI` and formats a whole disk
itself instead of using the firmware's SimpleFileSystem driver. `setup-disk.c`
owns 512-byte block I/O and the MBR; the MBR signature is `IROS`. Partition 1
starts at LBA 2048, is 64 MiB of FAT32 and carries the boot files; partition 2
starts right after it and fills the remaining 32-bit MBR sector count with
ext2. Disks larger than that count keep the excess unused and the installer
prints how many MiB are beyond the 2 TiB MBR limit. The writable-disk scan
skips the disk or media the installer booted from (exact BlockIo match, device
path prefix, then MediaId fallback), so a USB or virtual boot disk is not
offered as a target. `setup-fat32.c` writes the BPB, both FATs, FSInfo and the
directory tree by hand; the FAT32 volume is two sectors shorter than the
partition so the manifest in the ESP's last two sectors cannot be allocated as
file data. `setup-ext2.c` writes 4 KiB-block ext2 with 32768-block groups and
512-inode groups, plus a root inode with `.` and `..`; its last 2048 sectors
are excluded from block allocation and carry the two-header WAL v2 mount
record used by the runtime journal. The smallest accepted disk is 129 MiB;
128 MiB is rejected before any partition write.

The boot manager reads its manifest from the ESP's last two sectors
(`LastBlock` and `LastBlock - 1`), so it takes the ESP block device from the
loaded image handle instead of requiring `IRONMAN.BIN` files on a FAT volume.
`BOOTREQ.CFG` and `BOOTOK.BIN` are ordinary files in the ESP root: the boot
manager writes the slot request before `StartImage`, the kernel writes the
marker after the desktop is initialised, and the next boot confirms a trial
slot by matching the marker's slot and boot_id. The manifest lives on the ESP
regardless of partition offsets; a trial slot that fails to load or confirm
twice is rolled back to the previous slot with attempts reset. Slot A and
slot B both hold the same kernel on a fresh install; switching slots through
the boot menu bumps the manifest sequence.

`setup-payload.S` uses `.incbin` for the two EFI images. Zig caches assembly
output by source file contents, so changing `BOOTX64.EFI` alone leaves the
old kernel embedded in `SETUP.EFI`. The Makefile therefore gives the payload
object its own emptied `ZIG_LOCAL_CACHE_DIR` on every build.

## Interrupts

`entry.S` generates one stub per exception, with a synthetic error code for
the vectors that don't push one, plus one stub per legacy IRQ. They all
converge on `isr_common`, which saves the GP registers into `struct
pt_regs`, calls `do_interrupt` and `iretq`s back.

`isr_common` leaves the active CR3 untouched. Every user table copies the
supervisor-only kernel direct map from PML4 slot 0 and the high MMIO windows
from slots 128..255, so exceptions, IRQs and syscalls can run on whichever
task table is loaded; `schedule()` switches to `next->cr3` for a user task
and `kernel_cr3_save` for a kernel task.

PIC remap is 0x20..0x2f. PIT at 1 kHz, keyboard IRQ into a 256-byte ring.

## Memory

`bootmem_parse` walks the Multiboot map and records usable regions.
`page_alloc_init` lays a bitmap over 4 KiB frames, frees those regions, and
reserves the first MiB, the kernel image and the Multiboot info block.

Nine slab classes, 16 to 4096 bytes. A slab is one page. Every object
carries a 16-byte header with a magic, the cache index and the requested
size, which is what makes `kfree` able to find its own cache. `krealloc`
copies the payload into a fresh block and releases the old one.

The Rust side implements `GlobalAlloc` by calling `kmalloc`/`kfree` and
builds strings with `KString` over `core::fmt`, no std anywhere. The 64-bit
page frame numbers and the map-derived bitmap size are the reason a 6 GiB
guest works; see `rust/kernel/src/mm.rs`.

## Block devices

`drivers/block/ahci.c` scans PCI for class 0x010601, maps BAR5, resets the
HBA and probes every port whose DET field says a device is running.
`ahci-cmd.c` handles register access, command issue and the flush path.

PxSIG is only valid after the port is started with ST|FRE. Read it earlier
and you get whatever the firmware left behind. Ports reporting 0x101 are
SATA disks. Sector zero of each candidate is read, and whichever BPB parses
as FAT32 wins, so the firmware stick can't shadow the data disk.

READ DMA EXT, WRITE DMA EXT and FLUSH CACHE EXT share one command header, a
512-byte PRDT for data commands and a hand-built H2D register FIS. The FIS
follows the SATA field order, not the ATA port order.

## FAT32

`fat32.c` mounts and exposes the volume API. `fat32-io.c` parses the BPB
(the 32-bit FAT size sits at offset 36, and the FAT16 field at offset 22
has to be zero), follows chains and writes both FAT copies. `fat32-dir.c`
handles directory entries and iteration, `fat32-lfn.c` scans, validates and
writes VFAT long-name slots, case-insensitive matching, short `~N` aliases
and the 8.3 fallback, and `fat32-file.c` resolves nested directories and
implements create, mkdir, unlink, read and write.

The order inside a write is reserve, then link. Reverse it and a failed
allocation leaves a chain pointing at a cluster nobody owns. Overwrites
rebuild instead of extending, truncation frees the tail, and both halves of
the 32-bit cluster field get patched.

`fat32-vfs.c` mounts the FAT32 partition at `/disk`; the boot manager and
kernel locate it by taking the first `FAT32` partition's `start_lba` from the
partition table and adding that offset to every volume LBA. Inodes carry an
`struct inode_ops` table plus a private node with the parent directory
cluster and the 8.3 name; `fs/vfs.c` dispatches to those ops and leaves
inodes without ops on ramfs. `.` and `..` are resolved by the VFS from the
parent links, not by the FAT code. A write at a non-zero offset is a
read-modify-write, `create` installs a zero-length entry, and that is enough
for `touch` and `echo >` to work. `mkdir`, `rmdir`, `unlink`, `rename` and
`readdir` under `/disk` operate on 8.3 and long names; `fatfs` self-tests the
whole chain. `fat32_rename_entry()` removes the old short and long-name slots,
writes the new entry in the target directory and rewrites a moved directory's
`..` cluster; VFS checks permissions, sticky bits, an existing target and directory
ancestry before calling it. `fatput` stays block-level. FAT32 and NTFS writes go directly to the
block device followed by `block_flush`; there is no global WAL.

## ext2 journal

The ext2 volume uses a per-volume undo journal in its last 2048 sectors.
`fs/persist/wal.c` expects two header sectors at `journal_lba` and
`journal_lba + 1` with magic `IRONWAL2`, version 2 and CRC32 over the first
72 bytes; the higher stamp wins a torn header pair. Record areas start at
`journal_lba + 2` and hold 1023 two-sector entries. `wal_mount()` checks the
geometry and rolls back any header marked active by restoring each saved old
sector before clearing the header. `ext2_tx_begin()`/`ext2_tx_end()` wrap
ext2 metadata and file writes; `ext2_write_bytes()` logs the old sector and
flushes before writing the target. Volumes too small or without the reserve
fall back to direct writes. `ext2_rename()` starts one transaction, rewrites
the old and new directory blocks, and updates `..` when a directory moves to a
different parent; a failure aborts the transaction and keeps the old entry.
`tests/wal_test.c` runs the host-side rollback,
commit, abort and torn-header cases on a fake block device.

## Partitions and NTFS

`part.c` sits between the block device and the filesystem drivers. It reads
LBA 0, walks the MBR extended EBR chain or parses a GPT with its 128-entry
array, then reads each VBR and tags the partition NTFS or FAT32.
`part_print()` prints a line per partition; the Files window reads the same
`part_count()`/`part_get()` table.

NTFS begins at record 0. Its unnamed `$DATA` runlist locates `$MFT`; USA
fixups run before any record field is trusted. Directory entries come from
`$I30` INDEX_ROOT/INDEX_ALLOCATION, with UTF-16 names converted to UTF-8
including surrogate pairs. Reads serve resident and non-resident attributes.

Two details decide whether the volume shows up at all: the index attribute
is named `$I30`, and its value offset is relative to the start of the
attribute rather than the record. Both `FILE` and `INDX` blocks need the
same fixup pass.

`ntfs-vfs.c` mounts the active partition at `/c` and the rest at `/d`,
`/e`, ..., falling back to `/ntfsN` on a duplicate name.

## Permission-management foundation

`struct inode` carries mode, uid, gid and a security label. The VFS checks
directory search, file reads/writes, directory enumeration, creation and
unlink; sticky directories restrict unlink to the directory owner, file
owner or `CAP_FOWNER`. `chmod`, `chown`, `umask`, `id` and `label` are shell
commands. The boot task runs as uid 0 in `sysadm_t`; ring-3 demo tasks start
as uid/gid 65534 in `user_t`.

`security/security.c` applies owner/group/other DAC checks before a small
IronOS type-enforcement policy. Policy files contain rules of the
form `allow <domain> <type> <rwx>`. The built-in policy lets `sysadm_t`
manage all labels and gives `user_t` access to `user_home_t`, read/execute
access to `public_content_t`, and read/execute traversal of `unlabeled_t`.
Malformed or unreadable persisted policies clear the active rules and deny
non-admin MAC access; `CAP_MAC_ADMIN` remains available for recovery.

The shell requires a mounted ext2 volume at `/iron`; BIOS and UEFI boot paths
scan the disk for one and do not format disks automatically. First boot
prompts for an overlord password and persists a fixed-size account database at
`/iron/cfg/ironauth.bin` (overlord-owned, mode 0600, `system_conf_t`). Passwords use PBKDF2-HMAC-SHA-256 with 100,000 rounds
and a 128-bit RDRAND salt. If the CPU cannot provide RDRAND, account setup
fails rather than using a weak fallback. The shell provides `login`, `logout`,
`su [name]`, `sudo <command>`, `useradd <name>` and `passwd`; it hides password
input and applies a short lockout after repeated failed logins. Local accounts
are limited to four and receive a primary group matching their uid. UID
allocation is monotonic across account removal. `userdel` removes a local
account but deliberately retains its home directory and data. Account database
version 1 is upgraded on first read to version 2 without dropping accounts.
User home directories are mode 0700 and labeled `user_home_t`.

For QEMU, `run.bat full` attaches `build/disk.img` only when it already exists;
that disk needs a partition table and a writable ext2 partition with extended
attributes enabled. The FAT EFI system partition alone is not a permission
database, and the shell stays locked if `/iron` is unavailable.

`policy load <file>` validates a policy and saves it as
`/iron/cfg/ironos.policy`; boot loads that file before starting the shell.
An invalid policy is fail-closed. The policy engine supports `allow` rules
only.

The ext2 implementation is divided into `ext2.c` (block/inode primitives and
metadata reads), `ext2-file.c` (file I/O), `ext2-alloc.c` (bitmap allocation),
`ext2-dir.c` (directory mutation, unlink and xattrs), and `ext2-mount.c`
(mounting and inode construction). It persists inode uid/gid/mode and IronOS
label xattrs, and supports creating directories/files, direct and single-indirect
file growth, truncation, and unlinking files or empty directories with
block/inode reclamation. FAT32 and NTFS still synthesize ownership and mode and do not
persist permission metadata. Supplementary-group administration is not
implemented. SUID/SGID bits can be stored but do not change execution
credentials and must not be treated as an enforced privilege transition.

## Network

`net/net.c` defines `struct netdev_ops` (send, receive, get MAC), registers
devices, dispatches Ethernet frames and keeps the counters. A driver
registers one triple and the stack above never calls anything
driver-specific. `net-addr.c` and `arp.c` are the two files here that aren't
protocol handlers.

The Ethernet receive path rejects oversized frames and traffic addressed to
another unicast MAC, while counting discarded frames separately. Successful
transmits and transmit errors are accounted independently. Routing entries
accept only contiguous prefix masks and select the longest matching prefix.
ARP learns addresses from requests and replies, expires entries after 30
seconds and retries resolution at 250 ms intervals.

`virtio-net.c` is the reset/feature/netdev front end, `virtio-net-pci.c`
binds the legacy I/O window (vendor 0x1af4, device 0x1000/0x1041) and
reads the MAC, `virtio-net-ring.c` drives the split queues. Queue 0 receives,
queue 1 transmits. The rings sit in statically aligned pages and the used
ring goes on the next 4096-byte boundary, which the legacy layout requires.
Round that to 4 bytes and the driver polls a ring that never advances,
because the device writes its completions somewhere else entirely. Buffers
go back as soon as a frame is consumed and short frames get padded to 60
bytes.

The 8168 driver is `rtl8168.c` (probe, MAC, registration), `-hw.c`
(ERI/EPHY/PHY/MAC OCP access, chip decode from `TxConfig`), `-start.c`
(8168G share-FIFO handshake, ERI FIFO and pause setup, EPHY table, GPHY OCP
window at 0xa400; older parts go through `PHYAR`) and `-ring.c` (the two
256-byte aligned rings in hardware order `opts1`, `opts2`, `addr`, plus
`TCR`/`RCR`/`RMS`/`MTPS`, auto-negotiation and link polling). The stored
MAC lives in `MAC0_BKP` on parts that keep one. TX kicks through
`TxPoll.NPQ`. Interrupts stay masked; the core polls.

The B85S1 has an RTL8168G, PCI revision 0x0c. QEMU has no 8168 model, so
that path is only ever exercised on real hardware, and the boot log prints
chip, xid, BAR, MAC and link state so you can tell which branch ran.

DHCP is synchronous and runs inside `net_init`: DISCOVER, an OFFER or a
direct ACK (slirp answers with the ACK straight away), an optional REQUEST,
then address, mask, router and DNS. Replies are checked for transaction ID,
client MAC, IPv4 header and UDP length. Renewals merge missing fields from
the stored lease. The waits here spin on PIT channel 2 instead of the timer,
which isn't live yet during `net_init`.

IPv4 headers are 20 bytes with no options, checksums and TTL are validated,
and datagrams are fragmented/reassembled in fixed slots. ICMP handles echo
requests/replies; malformed fragments and overlapping ranges are rejected.
UDP keeps four receive slots, TCP is a single-connection client (SYN,
SYN-ACK, data, ACK, FIN) with sequence-wrap-aware acknowledgement checks,
and DNS sends and validates type-A queries. Only virtio-net has a slirp
fallback with fixed address, gateway and resolver. An 8168 without a lease
stays unaddressed on purpose. TCP also exposes a synchronous receive-callback
path for bounded streaming clients; the package fetcher uses it to write HTTP
body segments to ext2 while updating SHA-256. It accepts only HTTP responses
with a fixed Content-Length and requires the expected digest out of band.
There is no TLS implementation, so downloads are not confidential and the
digest must be trusted independently of the HTTP server.

## Processes

The GDT is six live entries, the TSS, and one unused. That padding exists
because the table is built by hand and therefore ends exactly where the
limit says it does; QEMU checks this and faults on `ltr` if the TSS
descriptor is last. The selector values are in the README.

Vector 0x80 is a DPL 3 interrupt gate to `isr80` for the IronOS syscall ABI.
`scheduler.md` has the frame layout and the traps.

Ring 3 is an ordinary task now: `TASK_FLAG_USER`, its own CR3, a kernel
stack from the BSS pool. `switch_to` writes CR3 on every user switch, and
`task_start` sets `TSS.rsp0` before entering. `user_enter_task` passes the
startup block in `rdi` and clears the other registers. The block is an
IronOS-owned `struct ironos_start` (magic `IRONSTAR`, see
`include/ironos/start.h`) placed on the initial stack with `execfn`, argv
strings and a NULL-terminated argv pointer array; there is no Linux-style
initial stack frame. `SYS_EXIT` stores the exit code and marks the task dead;
a task created by `SPAWN` stays waitable until its parent collects it with
`SYS_WAIT`, otherwise the next `schedule()` reaps it and releases the address
space.

Userland is layered like a libc-less runtime: `include/ironos/syscall.h`
holds only constants and ABI structs; `user/runtime/ironos_native.c` implements
every `ironos_*` wrapper and is the single ring-3 file with `int $0x80`;
`include/ironos/io/` declares the `io_*` API and `user/lib/io/` implements it.
The init, shell, desktop and bundled apps call `io_*` only, with no kernel
headers on their include path. Test probes link `ironos_native.o` directly.

The syscall table is defined in `include/ironos/syscall.h`: exit (with code),
write, getpid, sleep, time, uptime, mem_alloc, file open/read/write/close,
file seek, unlink, mkdir, stat, readdir, spawn, chdir, getcwd, rename, wait,
redirect, rmdir, pipe, dup2, mmap, procs, kill and console_read (0-28).
Four-argument calls pass the fourth argument in `r10`; userspace uses
`ironos_syscall4()`. Paths resolve relative to the task cwd and are lexically
normalised before VFS lookup; `rename` and `rmdir` dispatch through VFS ops and
work on ramfs, ext2 and FAT32. File handles live in the task struct (sixteen
slots); syscalls run on the caller's table and return negative errno values.
`spawn` copies the path and up to 16 argv strings into kernel memory and
starts the program through the ELF loader as a waitable child. `redirect` attaches a file inode to the task so
later `write` calls append to it instead of the console. The heap lives between
`USER_STACK_TOP` and `USER_STACK_TOP + 64 pages`; `MEM_ALLOC` and `MMAP` both
advance the same per-image cursor and map pages on demand. `PIPE` allocates a
1024-byte ring with reader/writer counts, blocking reads and writes and EOF or
`EPIPE` after the matching end closes; `DUP2` copies a handle and bumps the pipe
end count. `PROCS` copies up to 32 task records, `KILL` sets
`TASK_FLAG_SIGNALED` with exit code `128 + signal` and wakes a sleeping task,
and `CONSOLE_READ` waits for a line from the shell's foreground input buffer
and returns `-EINTR` when interrupted. `tests/syscall_probe.c` exercises the
full table, including wait/exit code, relative paths, rename, rmdir,
pipe/dup2, mmap, procs, kill and the parent/child spawn path, from ring 3.

The shell routes keyboard and serial bytes to the active foreground job when
one exists: characters are buffered until newline, Ctrl+C prints `^C` and calls
`task_signal(fg_pid, 2)`, and the shell reaps the job with
`task_try_wait_child()` before printing the exit status and restoring its
prompt. `run <program> [args...] &` skips the wait and reports the new pid;
`kill` and `sleep` are shell commands over the same signal and sleep paths.

The freestanding user runtime in `user/runtime/ironos_rt.c` wraps the syscall
ABI for `user/apps/edit.c`, `files.c` and `procs.c`. `scripts/ci-apps.sh`
compiles them with `zig cc`, links each as a `ET_DYN` `.apc`, and the initramfs
embeds them at `/bin` alongside `init.apc`, `sh.apc` and `desktop.apc`; shell
`run` falls back to `/bin` when `/iron/apps` has no matching file. The same
binaries are also packed with `tools/mexi-pack.c` into the optional
`ironos-apps-1.0.mexi` archive installed from `/disk` in the CI install test.

## Desktop

The UEFI build hands off to the framebuffer compositor. Six windows,
an icon column, a task bar, a start menu and a cursor; layout and window
behaviour are covered in the README.

The look is Fluent 2 with a neutral dark ramp. `gui-state.c` holds live
language, theme, DPI, clock, wallpaper and accent state; painters ask for
semantic colours (`gui_theme_surface/card/text/...`) and never a raw hex
value.
`gui-tokens.h` holds 6px control, 12px card/overlay, 10px tile and 16px pill
radii, the 4px spacing grid and the motion scale. 32px title bars, 48px task
bars, anti-aliased rounded silhouettes, a light top rim, one-pixel strokes,
contact shadows. Task bar and menu are acrylic: `gfx_blur_area_round()`
blurs the desktop and keeps the blur inside the silhouette,
`gfx_blend_pixel()` and `gfx_blend_fill()` composite,
`gui_acrylic_noise()` adds the grain.

`gui-state.c` holds the current language, theme, DPI tier, clock mode,
wallpaper style and accent. Painters read it through `COL_*` and `gui_l()`;
`gui-panel-settings.c` is the only writer. The 125% path calls
`gfx_set_ui_scale()` and `font_set_scale()` before `gui_relayout()`: layout
reads `gfx_ui_scale()`, and the glyph cache is keyed by the font percent, so
either call in the wrong order leaves stale geometry. Theme changes rebuild
the procedural wallpaper cache; without that the old palette stays behind
the new window colours.

`gui-anim.c` opens windows 92% to 100%, closes 100% to 92%, slides the menu
up from the bar, scales icons under the pointer, all on quadratic curves at
200ms. Everything is integer math clocked from the PIT, so the compositor
never touches floating point. `gfx_init()` allocates the back buffer at the
physical scanout size and `gfx_present()` copies whole rows without
scaling. `gui_scale_px()` applies a DPI tier (100%, or 125% at 1600x900 and
up) to geometry, bars, spacing, tiles and hit testing, so 125% is a reflow
and not a nearest-neighbour stretch.

`gui-wm.c` keeps desktop and scene caches; terminal, clock and cursor dirty
bits repaint only their rectangles and present through `gfx_present_rect()`.
`draw_window()` intersects the window content clip with the active damage
clip, so partial repaints cannot overwrite the rest of a window. Theme,
language, wallpaper and accent changes call `gui_desktop_invalidate()` to
rebuild the cached desktop. `gui_perf_read()` backs the shell `guiperf`
command with full/region/cursor frame counts and microsecond timings.

The font path is real TTF, not bitmaps. `font-ttf.c` parses
`head/hhea/maxp/hmtx/loca/glyf/cmap` (cmap format 4, segment count not
bounded), `font-raster.c` flattens quadratic outlines and accumulates 8x8
fixed-point subpixel coverage into 8-bit alpha, `font.c` defines the roles,
the per-size glyph cache, line metrics and UTF-8 drawing. Noto Sans and
Noto Sans Mono ASCII subsets plus a GB2312 Noto Sans SC subset sit in
`.rodata` under SIL OFL 1.1. Ramp is 12/14/16/20/28/42px. Unmapped code
points fall back to the SC face, and CJK advances two mono cells in the
terminal.

`wallpaper.c` reads `/disk/WALL.BMP` through the VFS, takes 24-bit
uncompressed BMP up to 1920x1200, turns BGR rows into cached 0x00RRGGBB
pixels and blits each frame. No file, or no FAT32 volume, and
`wallpaper_rebuild()` bakes a smooth resolution-native gradient with soft
aurora glows; there are no stars, dither dots or mountain ridges. App tile
art and the pointer follow the same rule: rounded gradient tiles and a
24x24 supersampled RGBA cursor, not 16x16 bitmap sprites.

Pointers come from two places. QEMU sends its emulated mouse to the PS/2
aux port by default, so `ps2mouse.c` enables aux, programs the 8042 config
byte for IRQ12, decodes three-byte packets and calls `gui_mouse_event()`.
IRQ12 is on the slave PIC, so `irq_enable()` has to unmask the master's
cascade IRQ2 as well or nothing ever arrives. The xHCI HID driver separately
enumerates a boot mouse on its own slot into the same path. Keys go through
`keyboard_feed()` from either source.

## Shell

The shell reads COM1 when there's data and the keyboard ring otherwise.
Tokens, `echo` with redirection, and a built-in table for the rest. While a
foreground program runs, input lines accumulate in `shell_fg_input` and are
delivered through `SYS_CONSOLE_READ`; Ctrl+C signals the job and the shell
reports its exit code before restoring the prompt. `run ... &` starts a
background task and prints its pid.

## Source layout

One responsibility per translation unit. The splits worth
naming: USB (HCD, ring engine, HID, IRQ — four files, `xhci.h` local to
them), the shell (editor, commands, fs, net, util), FAT32 and NTFS (mount,
IO, dir or attr, file, VFS glue), the GUI (core, wm, anim, material, input,
draw, taskbar, menu, cursor, one painter per panel), and HDA (controller,
io, verbs, codec, stream, pcm). Everything else is where you'd expect it.

```
arch/x86/        boot stub, descriptor tables, TSS, entry, PIC
arch/x86/uefi/   PE entry, boot services handoff, early console
kernel/          printk, panic, timer, syscall, proc, gfx, font, gui, shell
mm/              boot memory map (allocators are Rust)
fs/              vfs, ramfs, fat, ntfs
drivers/         tty, serial, rtc, char, usb, block, net, audio
net/             core, addr, arp, dhcp, ipv4, udp, tcp, dns
rust/kernel/     allocator, slab, vmm, global allocator, string
user/            ring 3 runtime, demo and bundled .apc applications
lib/             freestanding string and formatting
```
