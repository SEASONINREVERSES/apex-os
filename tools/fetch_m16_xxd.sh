#!/usr/bin/env bash
set -euo pipefail

DEST="third_party/xxd/xxd.c"
COMMIT="eeef7c77436a78cd27047b0f5fa6925d56de3cb0"
TAG="v9.1.1616"
URL="https://raw.githubusercontent.com/vim/vim/${COMMIT}/src/xxd/xxd.c"

mkdir -p "$(dirname "${DEST}")"
if [ ! -s "${DEST}" ]; then
    echo "[M16] Fetching unmodified upstream vim/src/xxd/xxd.c (${TAG}, commit ${COMMIT})..."
    curl -fsSL --retry 3 "${URL}" -o "${DEST}"
fi

if ! grep -Fq "xxd" "${DEST}"; then
    echo "[M16] ERROR: downloaded file does not look like xxd.c" >&2
    rm -f "${DEST}"
    exit 1
fi

echo "[M16] Upstream xxd.c ready (${TAG}, commit ${COMMIT}):"
sha256sum "${DEST}"
