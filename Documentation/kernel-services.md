# Kernel services added after 2.5.0

## Filesystem flush and usage

`IRONOS_SYS_FSYNC` (73), `IRONOS_SYS_STATFS` (74) and `IRONOS_SYS_SYNC` (75)
are exposed through `ironos_fsync()`, `ironos_statfs()`, `ironos_sync()` and
the `io_fsync()`, `io_fs_statfs()`, `io_sync()` wrappers. `struct io_statfs`
reports block size, total blocks, free blocks and `IO_FS_*` type.

ext2 reads `s_free_blocks_count` from the superblock. FAT32 scans the FAT once
on first query and maintains the free cluster count on allocate and free.
ramfs reports 4096-byte blocks and `IO_FS_RAMFS`.

The VFS page cache is covered by a spinlock; create, write, truncate and
unlink invalidate cached pages before and after the filesystem operation.

Shell commands: `sync` flushes the block layer; `df` prints `/iron` and
`/disk`.

## Advisory file locks

`IRONOS_SYS_FLOCK` (79) takes an open file handle and `IRONOS_LOCK_SH`,
`IRONOS_LOCK_EX`, `IRONOS_LOCK_NB` or `IRONOS_LOCK_UN`. Locks are keyed by
inode operations pointer and inode number. Blocking requests sleep in 10 ms
steps until conflicting holders release; close releases the caller's lock on
that inode and task exit releases every lock owned by the pid.

User entry point: `io_flock()`.

## Clipboard

`IRONOS_SYS_CLIP_SET` (76) and `IRONOS_SYS_CLIP_GET` (77) store up to 4096
bytes in a kernel buffer shared by all tasks. User wrappers are
`io_clipboard_set()`, `io_clipboard_get()` and `io_clipboard_clear()`.

Shell command: `clip set <text>`, `clip get`, `clip clear`. The line editor
uses `y <n>` to copy a line and `v [n]` to paste.

## Firewall

`net/firewall.c` evaluates up to 32 first-match rules on IPv4 and IPv6 frames
at both receive and transmit boundaries; the implicit default is accept.
Rules select action (`allow` or `deny`), protocol (`any`, `tcp`, `udp`,
`icmp`, `icmpv6`), IPv4 source with optional `/prefix`, and destination port.

Shell command:

```
fw add deny tcp 10.0.0.0/24 80
fw add deny icmp any any
fw list
fw del 1
fw clear
```

Drops increment the dropped counter reported by `fw list` and the network
receive drop statistic.

## DNS AAAA

`net_dns_lookup6()` sends a type 28 query to the configured IPv4 DNS server
and parses AAAA answers. `IRONOS_SYS_NET_DNS6` (78) copies a 16-byte address
to user space through `io_net_dns6()`; shell command `dns6 <name>` formats it
with `net_ipv6_format()`.

## Audit ring

`kernel/audit.c` keeps the most recent 64 events with sequence number, type,
uid, pid, result and a short detail string. Permission denials, login and user
management results, and power requests append entries. `IRONOS_SYS_AUDIT`
(80) formats the ring into a user buffer and optionally clears it.

Shell command: `audit`, `audit clear`; user wrapper: `io_audit()`.

## ACPI power management

`drivers/acpi/acpi.c` takes the RSDP physical address from the UEFI
configuration table saved before `ExitBootServices`, with an EBDA/BIOS-area
scan as fallback for legacy boots. It walks RSDT or XSDT to the FADT and DSDT,
parses `_S5` for `SLP_TYP`, reads the reset register and reset value from the
FADT, and writes `SLP_TYP | SLP_EN` with a 16-bit PM1_CNT access to PM1a and
PM1b. `acpi_reboot()` issues the FADT reset register write. `sys_power()`
tries these paths before the QEMU port fallbacks.

`scripts/ci-power.sh` boots an image built with `IRONOS_CI_ACPI_POWEROFF`;
after six seconds the kernel calls `acpi_poweroff()` and the test requires
QEMU to exit with `acpi: ... pm1a` in the serial log.

## TCP congestion control and window scaling

`net/tcp.c` advertises MSS, window scale and SACK-permitted in SYN and parses
the peer's options from SYN-ACK. `snd_wnd` is updated from every ACK scaled
by the negotiated shift, and the receive window is advertised scaled from a
64 KiB buffer. `net_tcp_send()` pipelines up to 16 segments bounded by
`min(cwnd, snd_wnd)`: slow start increases `cwnd` by acknowledged bytes,
congestion avoidance uses `MSS*MSS/cwnd`, three duplicate ACKs fast-retransmit
the oldest segment and cut `ssthresh`, and RTO retransmission backs off from
1 s to 16 s.

Shell command `tcpstream <ip> <port> <bytes>` opens a stream connection,
uploads a deterministic pattern and verifies the echoed bytes. The install
regression serves a local echo port and requires 20,000 bytes to round-trip.

## Desktop window and clipboard operations

Windows carry `minimized` and `resizable` state. The caption draws minimize
and close buttons; clicking a task-bar tile restores a minimized window or
minimizes the active one. Dragging the bottom-right grip resizes a window
with a 280x180 minimum. The graphical editor consumes keys while it is the
front-most window; Ctrl+C calls `io_clipboard_set()` and Ctrl+V pastes up to
255 bytes from `io_clipboard_get()` into the file buffer.
