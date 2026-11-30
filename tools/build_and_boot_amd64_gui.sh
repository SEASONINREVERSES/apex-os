#!/usr/bin/env bash
set -euo pipefail

TOOLCHAIN="${TOOLCHAIN:-clang}"
BUILD_DIR="build/amd64"
ISO_DIR="${BUILD_DIR}/isodir"
ISO_OUT="${BUILD_DIR}/apex_phase8_amd64_gui.iso"
DISK_IMG="${BUILD_DIR}/apex_disk64.img"

make ARCH=amd64 TOOLCHAIN="${TOOLCHAIN}"

mkdir -p "${ISO_DIR}/boot/grub"
cp "${BUILD_DIR}/apex_krnl64.elf" "${ISO_DIR}/boot/apex_krnl64.elf"

cat << 'EOF' > "${ISO_DIR}/boot/grub/grub.cfg"
set timeout=0
set default=0
menuentry "Project Monolith: Apex (Phase 8 amd64 Graphical Server)" {
    multiboot /boot/apex_krnl64.elf
    boot
}
EOF

grub-mkrescue -o "${ISO_OUT}" "${ISO_DIR}" >/dev/null 2>&1

echo "[*] Booting ${ISO_OUT} in Graphical qemu-system-x86_64 (-vga std + IDE + RTL8139)..."
qemu-system-x86_64 \
    -M pc \
    -cpu qemu64 \
    -m 256 \
    -vga std \
    -cdrom "${ISO_OUT}" \
    -drive "file=${DISK_IMG},format=raw,if=ide,index=0" \
    -netdev user,id=n0 \
    -device rtl8139,netdev=n0 \
    -serial stdio
