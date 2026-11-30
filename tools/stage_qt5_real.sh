#!/usr/bin/env bash
set -euo pipefail

OUT_DIR="${1:-third_party/qt5/bin}"
MSYS_REPO="https://repo.msys2.org/mingw/mingw64"
QT5_PKG_PIN="${QT5_PKG_PIN:-mingw-w64-x86_64-qt5-base-5.15.16-1-any.pkg.tar.zst}"

mkdir -p "${OUT_DIR}/platforms"
TMP_DIR="$(mktemp -d)"
trap 'rm -rf "${TMP_DIR}"' EXIT

echo "[QT5-STAGE] Attempting pinned MSYS2 package: ${QT5_PKG_PIN}"
PKG_URL="${MSYS_REPO}/${QT5_PKG_PIN}"
if ! curl -fsSL "${PKG_URL}" -o "${TMP_DIR}/qt5-base.pkg.tar.zst"; then
    echo "[QT5-STAGE] Pinned version not found on mirror; resolving latest qt5-base package..."
    PKG_NAME="$(curl -fsSL "${MSYS_REPO}/" | grep -oE 'mingw-w64-x86_64-qt5-base-5\.15\.[0-9]+-[0-9]+-any\.pkg\.tar\.zst' | sort -V | tail -n 1)"
    if [ -z "${PKG_NAME}" ]; then
        echo "[QT5-STAGE] ERROR: Could not resolve MSYS2 qt5-base package."
        exit 1
    fi
    PKG_URL="${MSYS_REPO}/${PKG_NAME}"
    curl -fsSL "${PKG_URL}" -o "${TMP_DIR}/qt5-base.pkg.tar.zst"
fi

if [ -n "${QT5_PKG_SHA256:-}" ]; then
    echo "${QT5_PKG_SHA256}  ${TMP_DIR}/qt5-base.pkg.tar.zst" | sha256sum -c -
fi

tar --zstd -xf "${TMP_DIR}/qt5-base.pkg.tar.zst" -C "${TMP_DIR}" \
    mingw64/bin/Qt5Core.dll \
    mingw64/bin/Qt5Gui.dll \
    mingw64/bin/Qt5Widgets.dll \
    mingw64/share/qt5/plugins/platforms/qwindows.dll

cp -f "${TMP_DIR}/mingw64/bin/Qt5Core.dll" "${OUT_DIR}/"
cp -f "${TMP_DIR}/mingw64/bin/Qt5Gui.dll" "${OUT_DIR}/"
cp -f "${TMP_DIR}/mingw64/bin/Qt5Widgets.dll" "${OUT_DIR}/"
cp -f "${TMP_DIR}/mingw64/share/qt5/plugins/platforms/qwindows.dll" "${OUT_DIR}/platforms/"

REQUIRED=(
    "${OUT_DIR}/Qt5Core.dll"
    "${OUT_DIR}/Qt5Gui.dll"
    "${OUT_DIR}/Qt5Widgets.dll"
    "${OUT_DIR}/platforms/qwindows.dll"
)
for f in "${REQUIRED[@]}"; do
    if [ ! -s "${f}" ]; then
        echo "[QT5-STAGE] ERROR: Required Qt5 binary missing or empty: ${f}"
        exit 1
    fi
done

echo "[QT5-STAGE] Verified all 4 upstream Qt 5.15 LTS binaries in ${OUT_DIR}."
