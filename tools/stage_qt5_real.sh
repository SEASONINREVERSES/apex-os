#!/usr/bin/env bash
set -euo pipefail

# Stages genuine upstream Qt 5.15 LTS Windows x64 DLLs (MSYS2 mingw64) into a target
# directory for FAT32 image mastering. Replaces the removed placeholder generator.

OUT_DIR="${1:-./build/upstream_qt5}"
mkdir -p "${OUT_DIR}/platforms"

QT5_PKG="$(curl -fsSL https://repo.msys2.org/mingw/mingw64/ | grep -oE 'mingw-w64-x86_64-qt5-base-[0-9][^"<>]*\.pkg\.tar\.zst' | grep -v '\.sig' | tail -n 1)"
if [ -z "$QT5_PKG" ]; then
    echo "Error: Could not resolve upstream MSYS2 qt5-base package." >&2
    exit 1
fi

TMP_DIR="$(mktemp -d)"
trap 'rm -rf "$TMP_DIR"' EXIT
echo "[STAGE_QT5] Downloading genuine upstream ${QT5_PKG}..."
curl -fsSL "https://repo.msys2.org/mingw/mingw64/${QT5_PKG}" -o "${TMP_DIR}/qt5-base.pkg.tar.zst"
tar --zstd -xf "${TMP_DIR}/qt5-base.pkg.tar.zst" -C "${TMP_DIR}"

for dll in Qt5Core.dll Qt5Gui.dll Qt5Widgets.dll Qt5Network.dll; do
    find "${TMP_DIR}" -iname "$dll" -exec cp -f {} "${OUT_DIR}/" \;
done
find "${TMP_DIR}" -iname "qwindows.dll" -exec cp -f {} "${OUT_DIR}/platforms/" \;

ls -lh "${OUT_DIR}" "${OUT_DIR}/platforms"
