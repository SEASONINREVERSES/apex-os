#!/usr/bin/env bash
set -euo pipefail

TOOLCHAIN="${TOOLCHAIN:-clang}"
BUILD_DIR="build"
ISO_DIR="${BUILD_DIR}/isodir"
ISO_OUT="${BUILD_DIR}/apex_phase5.iso"
DISK_IMG="${BUILD_DIR}/apex_disk.img"

make ARCH=i386 TOOLCHAIN="${TOOLCHAIN}"

mkdir -p "${ISO_DIR}/boot/grub"
cp "${BUILD_DIR}/apex_krnl.elf" "${ISO_DIR}/boot/apex_krnl.elf"

cat << 'EOF' > "${ISO_DIR}/boot/grub/grub.cfg"
set timeout=0
set default=0
menuentry "Auberon-OS (Phases 1-5 Graphical)" {
    multiboot /boot/apex_krnl.elf
    boot
}
EOF

grub-mkrescue -o "${ISO_OUT}" "${ISO_DIR}" >/dev/null 2>&1

echo "[*] Booting ${ISO_OUT} in Graphical QEMU (-vga std + IDE + RTL8139 NIC)..."
qemu-system-i386 \
    -M pc \
    -cpu pentium3,+nx \
    -m 256 \
    -vga std \
    -cdrom "${ISO_OUT}" \
    -drive "file=${DISK_IMG},format=raw,if=ide,index=0" \
    -netdev user,id=n0 \
    -device rtl8139,netdev=n0 \
    -serial stdio
