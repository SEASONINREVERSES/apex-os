#!/usr/bin/env bash
set -euo pipefail

# tools/verify_i386_freeze.sh
# Reproduce and verify the frozen Auberon-OS i386 baseline from a clean
# detached git worktree without modifying the caller's working tree.
#
# Usage:
#   bash tools/verify_i386_freeze.sh [git-ref]
# Default git-ref: i386-freeze-v0.2.38c

REF="${1:-i386-freeze-v0.2.38c}"
EXPECTED_COMMIT="42b154ea93884e05ad7ede6e60aeb91dc2568467"

if ! command -v git >/dev/null 2>&1; then
    echo "[I386_FREEZE_VERIFY] ERROR: git is required." >&2
    exit 2
fi

REPO_ROOT="$(git rev-parse --show-toplevel 2>/dev/null || true)"
if [ -z "${REPO_ROOT}" ] || [ ! -f "${REPO_ROOT}/Makefile" ]; then
    echo "[I386_FREEZE_VERIFY] ERROR: run inside the apex-os git repository." >&2
    exit 2
fi

RESOLVED="$(git -C "${REPO_ROOT}" rev-parse --verify "${REF}^{commit}" 2>/dev/null || true)"
if [ -z "${RESOLVED}" ]; then
    echo "[I386_FREEZE_VERIFY] ERROR: git ref '${REF}' not found. Run 'git fetch --tags' first." >&2
    exit 2
fi

echo "[I386_FREEZE_VERIFY] Ref       : ${REF}"
echo "[I386_FREEZE_VERIFY] Commit    : ${RESOLVED}"
if [ "${REF}" = "i386-freeze-v0.2.38c" ] && [ "${RESOLVED}" != "${EXPECTED_COMMIT}" ]; then
    echo "[I386_FREEZE_VERIFY] ERROR: expected ${EXPECTED_COMMIT}, got ${RESOLVED}" >&2
    exit 1
fi

MISSING_TOOLS=()
for tool in make gcc python3 grub-mkrescue xorriso qemu-system-i386 timeout; do
    if ! command -v "${tool}" >/dev/null 2>&1; then
        MISSING_TOOLS+=("${tool}")
    fi
done
if [ "${#MISSING_TOOLS[@]}" -gt 0 ]; then
    echo "[I386_FREEZE_VERIFY] ERROR: missing required toolchain/runtime tool(s): ${MISSING_TOOLS[*]}" >&2
    echo "[I386_FREEZE_VERIFY] Ubuntu/Debian install:" >&2
    echo "  sudo apt-get install -y gcc-multilib nasm mtools grub-pc-bin xorriso qemu-system-x86 python3 python3-pil fonts-dejavu-core" >&2
    exit 3
fi

if ! python3 -c "import PIL" >/dev/null 2>&1; then
    echo "[I386_FREEZE_VERIFY] ERROR: python3-pil (Pillow) is required for icon/font pack generation." >&2
    exit 3
fi

WT_DIR="$(mktemp -d "${TMPDIR:-/tmp}/apex_i386_freeze.XXXXXX")"
cleanup() {
    git -C "${REPO_ROOT}" worktree remove --force "${WT_DIR}" >/dev/null 2>&1 || rm -rf "${WT_DIR}"
}
trap cleanup EXIT

echo "[I386_FREEZE_VERIFY] Creating clean detached worktree at ${WT_DIR}..."
git -C "${REPO_ROOT}" worktree add --detach "${WT_DIR}" "${RESOLVED}" >/dev/null

(
    cd "${WT_DIR}"

    echo "[I386_FREEZE_VERIFY] 1/5 Building native Stage-1 host tools & checking shared -m32 parsers..."
    make host-tools
    mkdir -p build/host32
    if gcc -m32 -O2 -Wall -Wextra -Werror -std=c11 -Ipublic/include \
        tools/host_ldrtest.c lib/apex_ldr/ldr.c -o build/host32/host_ldrtest32 && \
       gcc -m32 -O2 -Wall -Wextra -Werror -std=c11 -Ipublic/include \
        tools/host_ldrfuzz.c lib/apex_ldr/ldr.c -o build/host32/host_ldrfuzz32 && \
       gcc -m32 -O2 -Wall -Wextra -Werror -std=c11 -Ipublic/include \
        -Ibase/ntos/mm tools/host_pe32test.c base/ntos/mm/pe.c -o build/host32/host_pe32test32; then
        ./build/host32/host_ldrtest32
        ./build/host32/host_ldrfuzz32
        ./build/host32/host_pe32test32
    else
        echo "[I386_FREEZE_VERIFY] ERROR: 32-bit glibc multilib compilation failed (install gcc-multilib)." >&2
        exit 3
    fi

    echo "[I386_FREEZE_VERIFY] 2/5 Building ARCH=i386 kernel, NATIVE.EXE, registry hive, and disk images..."
    make ARCH=i386 TOOLCHAIN=gcc all

    echo "[I386_FREEZE_VERIFY] 3/5 Packaging Multiboot v1 ISO (apex_os32.iso)..."
    mkdir -p build/isodir32/boot/grub
    cp build/apex_krnl.elf build/isodir32/boot/apex_krnl.elf
    cat << 'EOF' > build/isodir32/boot/grub/grub.cfg
set timeout=0
set default=0
menuentry "Auberon-OS i386 Frozen Baseline" {
    multiboot /boot/apex_krnl.elf
    boot
}
EOF
    grub-mkrescue -o build/apex_os32.iso build/isodir32 >/dev/null 2>&1

    echo "[I386_FREEZE_VERIFY] 4/5 Booting qemu-system-i386 (PAE+NX: -cpu pentium3,+nx)..."
    set +e
    (for _ in $(seq 1 12); do sleep 2; printf "\nci-exit\n"; done) 2>/dev/null | timeout 30s qemu-system-i386 \
        -M pc -cpu pentium3,+nx -m 256 \
        -device isa-debug-exit,iobase=0xf4,iosize=0x04 \
        -cdrom build/apex_os32.iso -boot d \
        -drive file=build/apex_disk.img,format=raw,if=ide,index=0 \
        -netdev user,id=n0 -device rtl8139,netdev=n0 \
        -serial stdio -display none > build/qemu_i386_serial.log 2>&1
    rc_nx=$?
    set -e
    if [ "${rc_nx}" -ne 33 ]; then
        cat build/qemu_i386_serial.log || true
        echo "[I386_FREEZE_VERIFY] FAIL: PAE+NX exit=${rc_nx} (expected 33)" >&2
        exit 1
    fi
    bash tools/verify_qemu_log.sh --i386 build/qemu_i386_serial.log
    bash tools/verify_qemu_log.sh --i386-self-test build/qemu_i386_serial.log

    echo "[I386_FREEZE_VERIFY] 5/5 Verifying i386 CPU fallback paths (PAE-no-NX & no-PAE)..."
    set +e
    (for _ in $(seq 1 12); do sleep 2; printf "\nci-exit\n"; done) 2>/dev/null | timeout 30s qemu-system-i386 \
        -M pc -cpu pentium3 -m 256 \
        -device isa-debug-exit,iobase=0xf4,iosize=0x04 \
        -cdrom build/apex_os32.iso -boot d \
        -drive file=build/apex_disk.img,format=raw,if=ide,index=0 \
        -netdev user,id=n0 -device rtl8139,netdev=n0 \
        -serial stdio -display none > build/qemu_i386_pae_no_nx.log 2>&1
    rc_pae=$?
    set -e
    if [ "${rc_pae}" -ne 33 ]; then
        cat build/qemu_i386_pae_no_nx.log || true
        echo "[I386_FREEZE_VERIFY] FAIL: PAE-no-NX exit=${rc_pae} (expected 33)" >&2
        exit 1
    fi
    bash tools/verify_qemu_log.sh --i386-pae-no-nx build/qemu_i386_pae_no_nx.log

    timeout 8s qemu-system-i386 \
        -M pc -cpu pentium -m 256 \
        -cdrom build/apex_os32.iso -boot d \
        -serial stdio -display none > build/qemu_i386_no_pae.log 2>&1 || true
    bash tools/verify_qemu_log.sh --i386-no-pae build/qemu_i386_no_pae.log
    bash tools/verify_qemu_log.sh --i386-fallbacks-self-test build/qemu_i386_pae_no_nx.log build/qemu_i386_no_pae.log
)

echo "[I386_FREEZE_VERIFY] PASS: ${REF} (${RESOLVED}) clean-checkout i386 verification succeeded."
