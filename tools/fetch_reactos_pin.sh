#!/usr/bin/env bash
# Apex OS — Pinned ReactOS Reference Checkout & License-Header Auditor (M31.2)
#
# Shallow-fetches ONLY the pinned ReactOS reference revision into build/reactos-pin/
# (never inside committed source directories) and extracts top-level COPYING files
# plus candidate file headers for file-level license verification before any import.
unset BASH_ENV
set -euo pipefail

REACTOS_REPO="https://github.com/reactos/reactos.git"
REACTOS_REV="9425bc517909906e8299c99653e2558c618a48bd"
OUT_DIR="build/reactos-pin"
CHECK_ONLY=0

usage() {
    cat << 'USAGE_EOF'
Usage: bash tools/fetch_reactos_pin.sh [OPTIONS]

Options:
  --out-dir DIR    Destination directory (default: build/reactos-pin)
  --check-only     Verify an existing checkout resolves to the exact pinned commit
  -h, --help       Show this help message
USAGE_EOF
}

while [ "$#" -gt 0 ]; do
    case "$1" in
        --out-dir)    OUT_DIR="$2"; shift 2 ;;
        --check-only) CHECK_ONLY=1; shift ;;
        -h|--help)    usage; exit 0 ;;
        *) echo "[REACTOS_PIN ERROR] Unknown option: $1" >&2; exit 2 ;;
    esac
done

SPARSE_PATHS=(
    "/COPYING"
    "/COPYING3"
    "/COPYING.LIB"
    "/COPYING.ARM"
    "/drivers/base/null"
    "/drivers/base/beep"
    "/ntoskrnl/io/iomgr/remlock.c"
    "/drivers/filesystems/ext2"
    "/drivers/network/dd/e1000"
    "/drivers/network/dd/rtl8139"
    "/sdk/lib/drivers/lwip"
    "/drivers/wdm/audio/drivers/ac97"
    "/drivers/wdm/audio/backpln/portcls"
    "/win32ss/gdi/eng/bitblt.c"
    "/win32ss/gdi/dib"
    "/sdk/lib/3rdparty/freetype/LICENSE.TXT"
    "/dll/win32/shlwapi"
    "/dll/win32/version"
)

if [ "${CHECK_ONLY}" -eq 1 ]; then
    if [ ! -d "${OUT_DIR}/.git" ]; then
        echo "[REACTOS_PIN FAIL] No git checkout at ${OUT_DIR}" >&2
        exit 1
    fi
    GOT="$(git -C "${OUT_DIR}" rev-parse HEAD)"
    if [ "${GOT}" != "${REACTOS_REV}" ]; then
        echo "[REACTOS_PIN FAIL] HEAD=${GOT}, expected ${REACTOS_REV}" >&2
        exit 1
    fi
    echo "[REACTOS_PIN PASS] ${OUT_DIR} matches ${REACTOS_REV}"
    exit 0
fi

mkdir -p "${OUT_DIR}"
if [ ! -d "${OUT_DIR}/.git" ]; then
    git -C "${OUT_DIR}" init -q
    git -C "${OUT_DIR}" remote add origin "${REACTOS_REPO}"
    git -C "${OUT_DIR}" config core.sparseCheckout true
fi

git -C "${OUT_DIR}" sparse-checkout set --no-cone "${SPARSE_PATHS[@]}"
git -C "${OUT_DIR}" fetch --depth 1 --filter=blob:none origin "${REACTOS_REV}"
git -C "${OUT_DIR}" checkout --detach -q "${REACTOS_REV}"

GOT="$(git -C "${OUT_DIR}" rev-parse HEAD)"
if [ "${GOT}" != "${REACTOS_REV}" ]; then
    echo "[REACTOS_PIN FAIL] Fetched HEAD=${GOT}, expected ${REACTOS_REV}" >&2
    exit 1
fi

REPORT="${OUT_DIR}/LICENSE_HEADER_SCAN.txt"
python3 -B - "${OUT_DIR}" "${REPORT}" << 'PY_SCAN'
import sys
from pathlib import Path

root = Path(sys.argv[1])
report = Path(sys.argv[2])
lines = [f"ReactOS Pinned Commit: {sys.argv[1]} -> 9425bc517909906e8299c99653e2558c618a48bd\n"]
for top in ("COPYING", "COPYING3", "COPYING.LIB", "COPYING.ARM"):
    p = root / top
    lines.append(f"TOP-LEVEL {top}: {'PRESENT (' + str(p.stat().st_size) + ' B)' if p.is_file() else 'ABSENT'}")
lines.append("")
for p in sorted(root.rglob("*")):
    if p.is_file() and ".git" not in p.parts and p.suffix in (".c", ".cpp", ".h", ".hpp", ".txt", ".TXT"):
        rel = p.relative_to(root).as_posix()
        head = " | ".join(
            ln.strip() for ln in p.read_text(encoding="utf-8", errors="replace").splitlines()[:12]
            if any(k in ln.lower() for k in ("license", "spdx", "copyright", "gpl", "bsd", "mit", "copying", "microsoft", "author", "programmer"))
        )
        lines.append(f"{rel}: {head[:220]}")
report.write_text("\n".join(lines) + "\n", encoding="utf-8")
print(f"[REACTOS_PIN] Header scan written to {report} ({len(lines)} lines)")
PY_SCAN

echo "[REACTOS_PIN PASS] Verified sparse checkout at ${REACTOS_REV}"
