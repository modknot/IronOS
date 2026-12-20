# SPDX-License-Identifier: GPL-2.0
#
# IronOS top-level build rules.

NAME		= IronOS

ARCH		?= x86

ifeq ($(OS),Windows_NT)
ZIG		?= zig
RUSTC		?= rustc
CC		:= $(ZIG) cc -target x86_64-freestanding-none
LD		:= $(ZIG) cc -target x86_64-freestanding-none
PLATFORM_CFLAGS	:= -mno-80387
PLATFORM_LDFLAGS :=
QEMU		?= qemu-system-x86_64
else
ZIG		?= zig
RUSTC		?= rustc
CC		:= gcc
LD		:= gcc
PLATFORM_CFLAGS	:= -fno-pie
PLATFORM_LDFLAGS := -no-pie
QEMU		?= qemu-system-x86_64
endif

IRONBUILD_CFLAGS := -std=gnu11 -ffreestanding -fno-stack-protector \
		   -fno-pic -mno-red-zone -mno-sse -mno-mmx \
		   -Wall -Wextra -Wno-unused-parameter \
		   -O2 -g -Iinclude -Iarch/$(ARCH)/include $(PLATFORM_CFLAGS) 		   -MMD -MP

IRONBUILD_AFLAGS := -Iinclude -Iarch/$(ARCH)/include

IRONBUILD_LDFLAGS := -nostdlib -Wl,-T,arch/$(ARCH)/kernel/ironos.lds \
		   -Wl,--build-id=none -Wl,-z,max-page-size=4096 $(PLATFORM_LDFLAGS)

obj-y := \
	arch/x86/boot/header.o \
	arch/x86/kernel/setup.o \
	arch/x86/kernel/entry.o \
	arch/x86/kernel/traps.o \
	arch/x86/kernel/irq.o \
	arch/x86/kernel/sched.o \
	kernel/printk.o \
	kernel/panic.o \
	kernel/time/timer.o \
	kernel/time/boottime.o \
	kernel/shell/shell.o \
	kernel/shell/shell-cmds.o \
	kernel/shell/shell-audio.o \
	kernel/shell/shell-fs.o \
	kernel/shell/shell-pkg.o \
	kernel/shell/shell-mexi.o \
	kernel/shell/shell-mexi-create.o \
	kernel/pkgdb.o \
	kernel/shell/shell-fetch.o \
	kernel/shell/shell-repo.o \
	kernel/shell/shell-net.o \
	kernel/shell/shell-util.o \
	kernel/sched/sched.o \
	kernel/sched/sched-demo.o \
	kernel/pipe.o \
	kernel/syscall.o \
	kernel/proc/user.o \
	kernel/proc/elf.o \
	kernel/proc/shm.o \
	kernel/proc/signal.o \
	user/user_prog.o \
	kernel/persist/settings.o \
	kernel/persist/log.o \
	kernel/persist/data.o \
	kernel/gfx/gfx.o \
	kernel/font/font-ttf.o \
	kernel/font/font-raster.o \
	kernel/font/font.o \
	assets/fonts/fonts.o \
	kernel/gui/gui.o \
	kernel/gui/gui-anim.o \
	kernel/gui/gui-material.o \
	kernel/gui/gui-state.o \
	kernel/gui/gui-lock.o \
	kernel/gui/gui-wm.o \
	kernel/gui/gui-input.o \
	kernel/gui/gui-draw.o \
	kernel/gui/gui-taskbar.o \
	kernel/gui/gui-startmenu.o \
	kernel/gui/gui-cursor.o \
	kernel/gui/gui-panel-terminal.o \
	kernel/gui/gui-panel-system.o \
	kernel/gui/gui-panel-files.o \
	kernel/gui/gui-panel-network.o \
	kernel/gui/gui-panel-clock.o \
	kernel/gui/gui-panel-settings.o \
	kernel/gui/wallpaper.o \
	lib/string.o \
	lib/vsprintf.o \
	lib/crc32.o \
	drivers/tty/console.o \
	drivers/tty/vga.o \
	drivers/serial/uart.o \
	drivers/rtc/rtc.o \
	drivers/audio/hda.o \
	drivers/audio/hda-io.o \
	drivers/audio/hda-verb.o \
	drivers/audio/hda-codec.o \
	drivers/audio/hda-stream.o \
	drivers/audio/hda-pcm.o \
	drivers/audio/hda-wav.o \
	drivers/char/keyboard.o \
	drivers/char/ps2mouse.o \
	drivers/usb/usb.o \
	drivers/usb/xhci.o \
	drivers/usb/xhci-ring.o \
	drivers/usb/xhci-hid.o \
	drivers/usb/xhci-irq.o \
	drivers/block/ahci.o \
	drivers/block/ahci-cmd.o \
	drivers/block/part.o \
	drivers/net/virtio-net.o \
	drivers/net/virtio-net-pci.o \
	drivers/net/virtio-net-ring.o \
	drivers/net/rtl8168.o \
	drivers/net/rtl8168-hw.o \
	drivers/net/rtl8168-start.o \
	drivers/net/rtl8168-ring.o \
	net/net.o \
	net/net-addr.o \
	net/route.o \
	net/arp.o \
	net/dhcp.o \
	net/dhcp-packet.o \
	net/ipv4.o \
	net/ipv4-frag.o \
	net/udp.o \
	net/tcp.o \
	net/dns.o \
	fs/vfs.o \
	fs/ramfs/ramfs.o \
	security/security.o \
	security/auth.o \
	security/sha512.o \
	security/ed25519.o \
	fs/persist/wal.o \
	fs/fat/fat32.o \
	fs/fat/fat32-io.o \
	fs/fat/fat32-dir.o \
	fs/fat/fat32-lfn.o \
	fs/fat/fat32-file.o \
	fs/fat/fat32-vfs.o \
	fs/ntfs/ntfs.o \
	fs/ntfs/ntfs-attr.o \
	fs/ntfs/ntfs-index.o \
	fs/ntfs/ntfs-file.o \
	fs/ntfs/ntfs-vfs.o \
	fs/ext2/ext2.o \
	fs/ext2/ext2-file.o \
	fs/ext2/ext2-alloc.o \
	fs/ext2/ext2-dir.o \
	fs/ext2/ext2-mount.o \
	init/main.o

OBJS := $(patsubst %.o,build/%.o,$(obj-y))

RUSTLIB := build/rust/libironos.a
RUST_SRCS := $(wildcard rust/kernel/src/*.rs)
RUSTFLAGS := --target x86_64-unknown-none --edition 2021 -O -C panic=abort \
	     -C debuginfo=2 --crate-type staticlib

all: ironos

$(RUSTLIB): $(RUST_SRCS)
	@mkdir -p $(dir $@)
	$(RUSTC) $(RUSTFLAGS) -o $@ rust/kernel/src/lib.rs
	@echo "  RUSTC   $@"

ironos: $(OBJS) $(RUSTLIB) arch/$(ARCH)/kernel/ironos.lds
	$(LD) $(IRONBUILD_LDFLAGS) -o $@ $(OBJS) $(RUSTLIB)
	@echo "  LD      $@"

build/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(IRONBUILD_CFLAGS) -c -o $@ $<

build/%.o: %.S
	@mkdir -p $(dir $@)
	$(CC) $(IRONBUILD_AFLAGS) -c -o $@ $<

iso: ironos
	@rm -rf build/iso
	@mkdir -p build/iso/boot/grub
	@cp ironos build/iso/boot/ironos
	@printf 'set timeout=0\nset default=0\nmenuentry "IronOS" {\n  multiboot /boot/ironos\n  boot\n}\n' > build/iso/boot/grub/grub.cfg
	grub-mkrescue -o build/ironos.iso build/iso
	@echo "  ISO     build/ironos.iso"

run: iso
	$(QEMU) -cdrom build/ironos.iso -display none -serial stdio -no-reboot

UEFI_C_SRCS := \
	arch/x86/uefi/uefi_main.c \
	arch/x86/uefi/uefi-kernel.c \
	arch/x86/uefi/uefi-console.c \
	arch/x86/kernel/setup.c \
	arch/x86/kernel/smp.c \
	arch/x86/kernel/traps.c \
	arch/x86/kernel/irq.c \
	kernel/printk.c \
	kernel/panic.c \
	kernel/time/timer.c \
	kernel/time/boottime.c \
	kernel/shell/shell.c \
	kernel/shell/shell-cmds.c \
	kernel/shell/shell-audio.c \
	kernel/shell/shell-fs.c \
	kernel/shell/shell-pkg.c \
	kernel/shell/shell-mexi.c \
	kernel/shell/shell-mexi-create.c \
	kernel/pkgdb.c \
	kernel/shell/shell-fetch.c \
	kernel/shell/shell-repo.c \
	kernel/shell/shell-net.c \
	kernel/shell/shell-util.c \
	kernel/sched/sched.c \
	kernel/sched/sched-demo.c \
	kernel/pipe.c \
	kernel/syscall.c \
	kernel/proc/user.c \
	kernel/proc/elf.c \
	kernel/proc/shm.c \
	kernel/proc/signal.c \
	kernel/persist/settings.c \
	kernel/persist/log.c \
	kernel/persist/data.c \
	kernel/gfx/gfx.c \
	kernel/font/font-ttf.c \
	kernel/font/font-raster.c \
	kernel/font/font.c \
	kernel/gui/gui.c \
	kernel/gui/gui-anim.c \
	kernel/gui/gui-material.c \
	kernel/gui/gui-state.c \
	kernel/gui/gui-lock.c \
	kernel/gui/gui-wm.c \
	kernel/gui/gui-input.c \
	kernel/gui/gui-draw.c \
	kernel/gui/gui-taskbar.c \
	kernel/gui/gui-startmenu.c \
	kernel/gui/gui-cursor.c \
	kernel/gui/gui-panel-terminal.c \
	kernel/gui/gui-panel-system.c \
	kernel/gui/gui-panel-files.c \
	kernel/gui/gui-panel-network.c \
	kernel/gui/gui-panel-clock.c \
	kernel/gui/gui-panel-settings.c \
	kernel/gui/gui-panel-editor.c \
	kernel/gui/gui-panel-viewer.c \
	kernel/gui/gui-panel-pkg.c \
	kernel/gui/wallpaper.c \
	lib/string.c \
	lib/vsprintf.c \
	lib/crc32.c \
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
	drivers/block/ahci.c \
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
	net/tls.c \
	net/tls-cert.c \
	net/dns.c \
	fs/vfs.c \
	fs/ramfs/ramfs.c \
	security/security.c \
	security/auth.c \
	security/sha512.c \
	security/ed25519.c \
	security/aes-gcm.c \
	security/x25519.c \
	security/rsa.c \
	security/tls-roots.c \
	fs/persist/wal.c \
	fs/fat/fat32.c \
	fs/fat/fat32-io.c \
	fs/fat/fat32-dir.c \
	fs/fat/fat32-lfn.c \
	fs/fat/fat32-file.c \
	fs/fat/fat32-vfs.c \
	fs/usb/usb-fat32.c \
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
	     build/uefi/sched.o build/uefi/user_prog.o \
	     build/uefi/assets/fonts/fonts.o
UEFI_RUSTLIB := build/uefi/libironos_rust.a
UEFI_RUSTFLAGS := --target x86_64-unknown-uefi --edition 2021 -O -C panic=abort \
		  --crate-type staticlib
UEFI_IMAGE := build/uefi/BOOTX64.EFI
BOOTMGR_IMAGE := build/uefi/BOOTMGR.EFI
SETUP_IMAGE := build/uefi/SETUP.EFI
UEFI_ESP := build/uefi/esp/EFI/BOOT
UEFI_CFLAGS := -target x86_64-uefi -ffreestanding -nostdlib -std=gnu11 -O2 \
	       -fno-stack-protector -mno-red-zone -Iinclude -Iarch/$(ARCH)/include
UEFI_CFLAGS += $(UEFI_EXTRA_CFLAGS)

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

build/uefi/user_prog.o: user/user_prog.S
	@mkdir -p $(dir $@)
	$(ZIG) cc $(UEFI_CFLAGS) -c -o $@ $<

build/uefi/assets/fonts/fonts.o: assets/fonts/fonts.S
	@mkdir -p $(dir $@)
	$(ZIG) cc $(UEFI_CFLAGS) -c -o $@ $<

clean:
	rm -rf build ironos

HOSTCC ?= cc
HOST_CFLAGS ?= -std=gnu11 -O2 -Wall -Wextra -Iinclude -UNDEBUG -fno-builtin -fno-tree-loop-distribute-patterns

build/tests/ed25519_test: tests/ed25519_test.c security/ed25519.c security/sha512.c
	@mkdir -p $(dir $@)
	$(HOSTCC) $(HOST_CFLAGS) -o $@ tests/ed25519_test.c security/ed25519.c security/sha512.c

test-ed25519: build/tests/ed25519_test
	$<

EXT2_TEST_SRCS := tests/ext2_test.c fs/vfs.c fs/ramfs/ramfs.c \
	fs/ext2/ext2.c fs/ext2/ext2-file.c fs/ext2/ext2-alloc.c \
	fs/ext2/ext2-dir.c fs/ext2/ext2-mount.c security/security.c \
	security/auth.c security/sha512.c kernel/pkgdb.c lib/string.c \
	lib/crc32.c fs/persist/wal.c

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

test: test-ed25519 test-ext2 test-wal

-include $(OBJS:.o=.d)

.PHONY: all iso run uefi clean test test-ed25519 test-ext2 test-wal
