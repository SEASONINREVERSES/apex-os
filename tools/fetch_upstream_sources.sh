#!/usr/bin/env bash
set -euo pipefail

# Reproducible, tag-pinned out-of-tree upstream source fetcher for Apex OS.
# All upstream trees are placed in git-ignored third_party/ so patches/ stay deterministic.
#
# Usage:
#   ./tools/fetch_upstream_sources.sh
#   INCLUDE_VLC=1 ./tools/fetch_upstream_sources.sh
#   INCLUDE_FIREFOX=1 ./tools/fetch_upstream_sources.sh

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
TP_DIR="${ROOT_DIR}/third_party"

WINE_TAG="${WINE_TAG:-wine-10.0}"
QT5_TAG="${QT5_TAG:-v5.15.2}"
VLC_TAG="${VLC_TAG:-3.0.21}"
FIREFOX_ESR_VER="${FIREFOX_ESR_VER:-115.46.0esr}"

INCLUDE_VLC="${INCLUDE_VLC:-0}"
INCLUDE_FIREFOX="${INCLUDE_FIREFOX:-0}"

mkdir -p "${TP_DIR}/wine-selective/dlls" "${TP_DIR}/qt5"

if [ ! -d "${TP_DIR}/wine-selective/dlls/msvcrt" ]; then
    echo "[FETCH] Cloning Wine (${WINE_TAG}) selective LGPL-2.1 upper-layer DLL sources..."
    TMP_WINE="$(mktemp -d)"
    trap 'rm -rf "$TMP_WINE"' EXIT
    git clone --depth 1 --branch "${WINE_TAG}" https://github.com/wine-mirror/wine.git "${TMP_WINE}/wine"
    cp -f "${TMP_WINE}/wine/LICENSE" "${TMP_WINE}/wine/COPYING.LIB" "${TP_DIR}/wine-selective/" 2>/dev/null || true
    cp -r "${TMP_WINE}/wine/include" "${TP_DIR}/wine-selective/"
    for dll in msvcrt ucrtbase comctl32 comdlg32 shell32 shlwapi ole32 oleaut32 \
               winmm imm32 dwmapi uxtheme version crypt32 bcrypt; do
        if [ -d "${TMP_WINE}/wine/dlls/${dll}" ]; then
            cp -r "${TMP_WINE}/wine/dlls/${dll}" "${TP_DIR}/wine-selective/dlls/"
        fi
    done
    echo "${WINE_TAG}" > "${TP_DIR}/wine-selective/UPSTREAM_TAG.txt"
fi

if [ ! -d "${TP_DIR}/qt5/qtbase" ]; then
    echo "[FETCH] Cloning Qt 5.15 LTS qtbase (${QT5_TAG})..."
    git clone --depth 1 --branch "${QT5_TAG}" https://github.com/qt/qtbase.git "${TP_DIR}/qt5/qtbase"
    echo "${QT5_TAG}" > "${TP_DIR}/qt5/UPSTREAM_TAG.txt"
fi

if [ "$INCLUDE_VLC" = "1" ] && [ ! -d "${TP_DIR}/vlc/vlc-3.0" ]; then
    echo "[FETCH] Cloning VLC 3.0 LTS (${VLC_TAG})..."
    mkdir -p "${TP_DIR}/vlc"
    git clone --depth 1 --branch "${VLC_TAG}" https://github.com/videolan/vlc-3.0.git "${TP_DIR}/vlc/vlc-3.0"
    echo "${VLC_TAG}" > "${TP_DIR}/vlc/UPSTREAM_TAG.txt"
fi

if [ "$INCLUDE_FIREFOX" = "1" ] && [ ! -d "${TP_DIR}/firefox" ]; then
    echo "[FETCH] Fetching Firefox ESR (${FIREFOX_ESR_VER}) source tarball (aspirational Tier 4)..."
    mkdir -p "${TP_DIR}/firefox"
    curl -fsSL "https://archive.mozilla.org/pub/firefox/releases/${FIREFOX_ESR_VER}/source/firefox-${FIREFOX_ESR_VER}.source.tar.xz" \
        -o "${TP_DIR}/firefox-esr.tar.xz"
    tar -xJf "${TP_DIR}/firefox-esr.tar.xz" -C "${TP_DIR}/firefox"
    rm -f "${TP_DIR}/firefox-esr.tar.xz"
    echo "${FIREFOX_ESR_VER}" > "${TP_DIR}/firefox/UPSTREAM_TAG.txt"
fi

echo "[FETCH] Done. Pinned upstream sources staged in ${TP_DIR}."
