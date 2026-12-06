#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Boot IronOS in QEMU from the generated boot ISO with the serial console
# attached to the terminal.
set -e

ISO=${1:-build/ironos.iso}
QEMU=${QEMU:-qemu-system-x86_64}

exec "$QEMU" \
	-cdrom "$ISO" \
	-m 256M \
	-display none \
	-serial stdio \
	-no-reboot
