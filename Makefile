# SPDX-License-Identifier: GPL-2.0
#
# IronOS top-level build rules.

ARCH		?= x86

ZIG		?= zig
RUSTC		?= rustc
QEMU		?= qemu-system-x86_64

UEFI_C_SRCS := \
	arch/x86/uefi/uefi_main.c \
	arch/x86/uefi/uefi-kernel.c \
	arch/x86/uefi/uefi-console.c \
	arch/x86/uefi/uefi-splash.c \
	arch/x86/kernel/setup.c \
	arch/x86/kernel/smp.c \
	arch/x86/kernel/traps.c \
	arch/x86/kernel/irq.c \
	arch/x86/kernel/lapic.c \
	kernel/printk.c \
	kernel/audit.c \
	kernel/panic.c \
	kernel/time/timer.c \
	kernel/time/boottime.c \
	kernel/time/random.c \
	kernel/sched/sched.c \
	kernel/sched/sched-proc.c \
	kernel/sched/sched-demo.c \
	kernel/pipe.c \
	kernel/input.c \
	kernel/display.c \
	kernel/sysinfo.c \
	kernel/unix.c \
	kernel/authsys.c \
	kernel/net_svc.c \
	kernel/initramfs.c \
	kernel/syscall.c \
	kernel/syscall-fs.c \
	kernel/syscall-proc.c \
	kernel/syscall-sys.c \
	kernel/syscall-net.c \
	kernel/syscall-ui.c \
	kernel/proc/elf.c \
	kernel/proc/elf-reloc.c \
	kernel/proc/umem.c \
	kernel/proc/uvma.c \
	kernel/proc/shm.c \
	kernel/proc/signal.c \
	kernel/proc/procfs.c \
	kernel/persist/log.c \
	kernel/persist/data.c \
	lib/string.c \
	lib/vsprintf.c \
	lib/crc32.c \
	drivers/tty/tty.c \
	drivers/tty/console.c \
	drivers/tty/vga.c \
	drivers/serial/uart.c \
	drivers/rtc/rtc.c \
	drivers/audio/hda.c \
	drivers/audio/hda-io.c \
	drivers/audio/hda-verb.c \
	drivers/audio/hda-codec.c \
	drivers/audio/hda-stream.c \
	drivers/audio/hda-pcm.c \
	drivers/audio/hda-wav.c \
	drivers/char/keyboard.c \
	drivers/char/ps2mouse.c \
	drivers/usb/usb.c \
	drivers/usb/xhci.c \
	drivers/usb/xhci-ring.c \
	drivers/usb/xhci-hid.c \
	drivers/usb/xhci-msc.c \
	drivers/usb/xhci-irq.c \
	drivers/acpi/acpi.c \
	drivers/block/ahci.c \
	drivers/block/nvme.c \
	drivers/block/ahci-cmd.c \
	drivers/block/part.c \
	drivers/net/virtio-net.c \
	drivers/net/virtio-net-pci.c \
	drivers/net/virtio-net-ring.c \
	drivers/net/rtl8168.c \
	drivers/net/rtl8168-hw.c \
	drivers/net/rtl8168-start.c \
	drivers/net/rtl8168-ring.c \
	net/net.c \
	net/net-addr.c \
	net/route.c \
	net/arp.c \
	net/dhcp.c \
	net/dhcp-packet.c \
	net/ipv4.c \
	net/ipv4-frag.c \
	net/udp.c \
	net/tcp.c \
	net/ipv6.c \
	net/dns.c \
	net/firewall.c net/nat.c \
	net/firewall-parse.c \
	net/firewall-conn.c \
	fs/vfs.c \
	fs/locks.c \
	fs/ramfs/ramfs.c \
	security/security.c \
	security/auth.c \
	fs/persist/wal.c \
	fs/fat/fat32.c fs/exfat/exfat.c fs/exfat/exfat-dir.c fs/exfat/exfat-vfs.c \
	fs/fat/fat32-io.c \
	fs/fat/fat32-dir.c \
	fs/fat/fat32-lfn.c \
	fs/fat/fat32-file.c \
	fs/fat/fat32-vfs.c \
	fs/usb/usb-fat32.c \
	fs/usb/usb-fat32-write.c \
	fs/ntfs/ntfs.c \
	fs/ntfs/ntfs-attr.c \
	fs/ntfs/ntfs-index.c \
	fs/ntfs/ntfs-file.c \
	fs/ntfs/ntfs-vfs.c \
	fs/ntfs/ntfs-ops.c \
	fs/ext2/ext2.c \
	fs/ext2/ext2-file.c \
	fs/ext2/ext2-alloc.c \
	fs/ext2/ext2-dir.c \
	fs/ext2/ext2-mount.c

UEFI_OBJS := $(patsubst %.c,build/uefi/%.o,$(UEFI_C_SRCS)) build/uefi/entry.o \
	     build/uefi/sched.o build/uefi/fpu.o build/uefi/smp-trampoline-blob.o \
	     build/uefi/assets/initramfs/initramfs.o
RUST_SRCS := $(wildcard rust/kernel/src/*.rs)
UEFI_RUSTLIB := build/uefi/libironos_rust.a
UEFI_RUSTFLAGS := --target x86_64-unknown-uefi --edition 2021 -O -C panic=abort \
		  --crate-type staticlib
UEFI_IMAGE := build/uefi/BOOTX64.EFI
BOOTMGR_IMAGE := build/uefi/BOOTMGR.EFI
SETUP_IMAGE := build/uefi/SETUP.EFI
UEFI_ESP := build/uefi/esp/EFI/BOOT
UEFI_CFLAGS := -target x86_64-uefi -ffreestanding -nostdlib -std=gnu11 -O2 \
	       -fno-stack-protector -mno-red-zone -mno-sse -mno-sse2 -mno-mmx -mno-avx \
	       -Iinclude -Iarch/$(ARCH)/include
UEFI_CFLAGS += $(UEFI_EXTRA_CFLAGS)

APP_APCS := build/apps/init.apc build/apps/sh.apc build/apps/desktop.apc \
	    build/apps/edit.apc build/apps/files.apc build/apps/procs.apc \
	    build/apps/vnc.apc
APP_STAMP := build/apps/.stamp
APP_SRCS := $(shell find user -name '*.c' -o -name '*.h' -o -name '*.S' 2>/dev/null) \
	    scripts/ci-apps.sh assets/fonts/fonts.S assets/fonts/*.ttf lib/vsprintf.c

$(APP_STAMP): $(APP_SRCS) assets/initramfs/initramfs.S
	@mkdir -p build/apps
	bash scripts/ci-apps.sh
	@touch $@

apps: $(APP_STAMP)

$(APP_APCS): $(APP_STAMP)
	@test -f $@

uefi: $(UEFI_IMAGE) $(BOOTMGR_IMAGE) $(SETUP_IMAGE)

bootmap: $(UEFI_OBJS) $(UEFI_RUSTLIB)
	$(ZIG) lld-link /subsystem:efi_application /entry:EfiMain /nodefaultlib /out:build/uefi/BOOTX64-map.efi /map:build/uefi/kernel.map $(UEFI_OBJS) $(UEFI_RUSTLIB)
	@echo "  MAP     build/uefi/kernel.map"

$(SETUP_IMAGE): build/uefi/arch/x86/uefi/setup.o build/uefi/arch/x86/uefi/setup-disk.o build/uefi/arch/x86/uefi/setup-fat32.o build/uefi/arch/x86/uefi/setup-ext2.o build/uefi/arch/x86/uefi/setup-payload.o build/uefi/lib/string.o build/uefi/lib/crc32.o build/uefi/lib/vsprintf.o
	$(ZIG) cc -target x86_64-uefi -nostdlib -Wl,--subsystem,efi_application -o $@ $^
	@echo "  UEFI    $@"

build/uefi/arch/x86/uefi/setup-payload.o: arch/x86/uefi/setup-payload.S $(UEFI_IMAGE) $(BOOTMGR_IMAGE)
	@mkdir -p $(dir $@)
	@rm -rf build/uefi/.payload-cache
	ZIG_LOCAL_CACHE_DIR=build/uefi/.payload-cache $(ZIG) cc $(UEFI_CFLAGS) -c -o $@ $<


$(BOOTMGR_IMAGE): build/uefi/arch/x86/uefi/bootmgr.o build/uefi/lib/string.o build/uefi/lib/crc32.o
	$(ZIG) cc -target x86_64-uefi -nostdlib -Wl,--subsystem,efi_application -o $@ $^
	@echo "  UEFI    $@"

$(UEFI_RUSTLIB): $(RUST_SRCS)
	@mkdir -p $(dir $@)
	$(RUSTC) $(UEFI_RUSTFLAGS) -o $@ rust/kernel/src/lib.rs
	@echo "  RUSTC   $@ (uefi)"

$(UEFI_IMAGE): $(UEFI_OBJS) $(UEFI_RUSTLIB)
	$(ZIG) cc -target x86_64-uefi -nostdlib -Wl,--subsystem,efi_application -o $@ $(UEFI_OBJS) $(UEFI_RUSTLIB)
	@mkdir -p $(UEFI_ESP)
	@cp $@ $(UEFI_ESP)/BOOTX64.EFI
	@echo "  UEFI    $@"

build/uefi/%.o: %.c
	@mkdir -p $(dir $@)
	$(ZIG) cc $(UEFI_CFLAGS) -c -o $@ $<

build/uefi/entry.o: arch/x86/kernel/entry.S
	@mkdir -p $(dir $@)
	$(ZIG) cc $(UEFI_CFLAGS) -c -o $@ $<

build/uefi/sched.o: arch/x86/kernel/sched.S
	@mkdir -p $(dir $@)
	$(ZIG) cc $(UEFI_CFLAGS) -c -o $@ $<

build/uefi/fpu.o: arch/x86/kernel/fpu.S
	@mkdir -p $(dir $@)
	$(ZIG) cc $(UEFI_CFLAGS) -c -o $@ $<

build/uefi/smp-trampoline.o: arch/x86/kernel/smp-trampoline.S
	@mkdir -p $(dir $@)
	as --64 -o $@ $<

build/uefi/smp-trampoline.bin: build/uefi/smp-trampoline.o
	ld -m elf_x86_64 -Ttext=0x8000 --oformat=binary -o $@ $<

build/uefi/smp-trampoline-blob.o: arch/x86/kernel/smp-trampoline-blob.S build/uefi/smp-trampoline.bin
	@mkdir -p $(dir $@)
	@rm -rf build/uefi/.tramp-cache
	ZIG_LOCAL_CACHE_DIR=build/uefi/.tramp-cache $(ZIG) cc $(UEFI_CFLAGS) -c -o $@ $<

build/uefi/assets/initramfs/initramfs.o: assets/initramfs/initramfs.S $(APP_APCS)
	@mkdir -p $(dir $@)
	@rm -rf build/uefi/.initramfs-cache
	ZIG_LOCAL_CACHE_DIR=build/uefi/.initramfs-cache $(ZIG) cc $(UEFI_CFLAGS) -c -o $@ $<

clean:
	rm -rf build ironos

HOSTCC ?= cc
HOST_CFLAGS ?= -std=gnu11 -O2 -Wall -Wextra -Iinclude -UNDEBUG -fno-builtin -fno-tree-loop-distribute-patterns

build/tests/ed25519_test: tests/ed25519_test.c user/lib/ed25519.c user/lib/sha512.c
	@mkdir -p $(dir $@)
	$(HOSTCC) $(HOST_CFLAGS) -o $@ tests/ed25519_test.c user/lib/ed25519.c user/lib/sha512.c

test-ed25519: build/tests/ed25519_test
	$<

EXT2_TEST_SRCS := tests/ext2_test.c fs/vfs.c fs/ramfs/ramfs.c \
	fs/ext2/ext2.c fs/ext2/ext2-file.c fs/ext2/ext2-alloc.c \
	fs/ext2/ext2-dir.c fs/ext2/ext2-mount.c security/security.c \
	security/auth.c user/lib/sha512.c user/lib/pkgdb.c lib/string.c \
	lib/crc32.c fs/persist/wal.c kernel/audit.c tests/host_io.c

build/tests/ext2_test: $(EXT2_TEST_SRCS)
	@mkdir -p $(dir $@)
	$(HOSTCC) $(HOST_CFLAGS) -o $@ $(EXT2_TEST_SRCS)

test-ext2: build/tests/ext2_test
	$<

build/tests/wal_test: tests/wal_test.c fs/persist/wal.c lib/string.c lib/crc32.c
	@mkdir -p $(dir $@)
	$(HOSTCC) $(HOST_CFLAGS) -o $@ tests/wal_test.c fs/persist/wal.c \
		lib/string.c lib/crc32.c

test-wal: build/tests/wal_test
	$<

FW_TEST_SRCS := tests/firewall_test.c net/firewall.c net/firewall-parse.c \
	net/firewall-conn.c lib/string.c

build/tests/firewall_test: $(FW_TEST_SRCS) include/kernel/firewall.h net/firewall.h
	@mkdir -p $(dir $@)
	$(HOSTCC) $(HOST_CFLAGS) -o $@ $(FW_TEST_SRCS)

test-fw: build/tests/firewall_test
	$<

EXFAT_TEST_SRCS := tests/exfat_test.c fs/exfat/exfat.c fs/exfat/exfat-dir.c \
	lib/string.c

build/tests/exfat_test: $(EXFAT_TEST_SRCS)
	@mkdir -p $(dir $@)
	$(HOSTCC) $(HOST_CFLAGS) -o $@ $(EXFAT_TEST_SRCS)

test-exfat: build/tests/exfat_test
	$<

test: test-ed25519 test-ext2 test-wal test-fw test-exfat

.PHONY: all apps uefi bootmap clean test test-ed25519 test-ext2 test-wal test-fw test-exfat

all: uefi
