#!/usr/bin/env bash
set -euo pipefail

# Fetch and SHA-256 verify pinned unmodified upstream C sources for Milestone 27:
#   1. madler/zlib v1.3.2 (Zlib License) -> third_party/zlib/
#   2. mity/md4c   v0.6.0 (MIT License)  -> third_party/md4c/
# Zero source modifications are performed.

CACHE_DIR="third_party/.cache"
mkdir -p "${CACHE_DIR}"

fetch_and_verify() {
    local label="$1"
    local tarball="$2"
    local exp_sha="$3"
    local exp_size="$4"
    shift 4
    local urls=("$@")

    if [ -s "${tarball}" ]; then
        local cur_sha
        cur_sha="$(sha256sum "${tarball}" | awk '{print $1}')"
        if [ "${cur_sha}" != "${exp_sha}" ]; then
            echo "[M27] Cached ${label} tarball hash mismatch (${cur_sha}); re-fetching..."
            rm -f "${tarball}"
        fi
    fi

    if [ ! -s "${tarball}" ]; then
        local ok=0
        for u in "${urls[@]}"; do
            echo "[M27] Fetching unmodified upstream ${label} from ${u}..."
            if curl -fsSL --retry 3 --retry-delay 2 "${u}" -o "${tarball}.part"; then
                mv -f "${tarball}.part" "${tarball}"
                ok=1
                break
            fi
            rm -f "${tarball}.part"
        done
        if [ "${ok}" -ne 1 ]; then
            echo "[M27] FAIL: could not download ${label}" >&2
            exit 1
        fi
    fi

    local got_size
    got_size="$(wc -c < "${tarball}" | tr -d '[:space:]')"
    if [ "${got_size}" != "${exp_size}" ]; then
        echo "[M27] FAIL: ${label} size mismatch (got ${got_size}, expected ${exp_size})" >&2
        exit 1
    fi
    echo "${exp_sha}  ${tarball}" | sha256sum -c -
}

# 1. madler/zlib v1.3.2 (2026-02-17, addresses 7ASecurity audit incl. CVE-2026-27171)
ZLIB_VER="1.3.2"
ZLIB_TGZ="${CACHE_DIR}/zlib-${ZLIB_VER}.tar.gz"
ZLIB_SHA="bb329a0a2cd0274d05519d61c667c062e06990d72e125ee2dfa8de64f0119d16"
ZLIB_SZ="1502830"
ZLIB_DIR="third_party/zlib"

fetch_and_verify \
    "zlib v${ZLIB_VER}" \
    "${ZLIB_TGZ}" \
    "${ZLIB_SHA}" \
    "${ZLIB_SZ}" \
    "https://github.com/madler/zlib/releases/download/v${ZLIB_VER}/zlib-${ZLIB_VER}.tar.gz"

if [ ! -f "${ZLIB_DIR}/.apex_sha256" ] || [ "$(cat "${ZLIB_DIR}/.apex_sha256")" != "${ZLIB_SHA}" ]; then
    rm -rf "${ZLIB_DIR}"
    mkdir -p "${ZLIB_DIR}"
    tar -xzf "${ZLIB_TGZ}" --strip-components=1 -C "${ZLIB_DIR}"
    test -f "${ZLIB_DIR}/test/minigzip.c"
    test -f "${ZLIB_DIR}/zconf.h"
    test -f "${ZLIB_DIR}/zlib.h"
    printf '%s\n' "${ZLIB_SHA}" > "${ZLIB_DIR}/.apex_sha256"
fi
echo "[M27] Upstream zlib v${ZLIB_VER} SHA-256 verified -> ${ZLIB_DIR}/"

# 2. mity/md4c v0.6.0 (2026-09-17, MIT License)
MD4C_VER="0.6.0"
MD4C_TGZ="${CACHE_DIR}/md4c-v${MD4C_VER}.tar.gz"
MD4C_SHA="4d151298125a81da3b2efa2e0eed8bdb7a9318569804e4fa4d7a2375ab83ef70"
MD4C_SZ="268862"
MD4C_DIR="third_party/md4c"

fetch_and_verify \
    "md4c v${MD4C_VER}" \
    "${MD4C_TGZ}" \
    "${MD4C_SHA}" \
    "${MD4C_SZ}" \
    "https://github.com/mity/md4c/archive/refs/tags/v${MD4C_VER}.tar.gz" \
    "https://codeload.github.com/mity/md4c/tar.gz/v${MD4C_VER}"

if [ ! -f "${MD4C_DIR}/.apex_sha256" ] || [ "$(cat "${MD4C_DIR}/.apex_sha256")" != "${MD4C_SHA}" ]; then
    rm -rf "${MD4C_DIR}"
    mkdir -p "${MD4C_DIR}"
    tar -xzf "${MD4C_TGZ}" --strip-components=1 -C "${MD4C_DIR}"
    test -f "${MD4C_DIR}/src/md4c.c"
    test -f "${MD4C_DIR}/src/md4c-html.c"
    test -f "${MD4C_DIR}/src/entity.c"
    test -f "${MD4C_DIR}/md2html/cmdline.c"
    test -f "${MD4C_DIR}/md2html/md2html.c"
    printf '%s\n' "${MD4C_SHA}" > "${MD4C_DIR}/.apex_sha256"
fi
echo "[M27] Upstream md4c v${MD4C_VER} SHA-256 verified -> ${MD4C_DIR}/"
