#!/usr/bin/env bash
set -euo pipefail

DEST="third_party/xxd/xxd.c"
COMMIT="eeef7c77436a78cd27047b0f5fa6925d56de3cb0"
TAG="v9.1.1616"
SHA256="722d845d0457d22648fb0a960f81c9098d59ad8df0a437a716edb8ac1a7d5fb3"
URL="https://raw.githubusercontent.com/vim/vim/${COMMIT}/src/xxd/xxd.c"

mkdir -p "$(dirname "${DEST}")"
if [ ! -s "${DEST}" ]; then
    echo "[M16] Fetching unmodified upstream vim/src/xxd/xxd.c (${TAG}, commit ${COMMIT})..."
    curl -fsSL --retry 3 "${URL}" -o "${DEST}"
fi

echo "${SHA256}  ${DEST}" | sha256sum -c -
echo "[M16] Upstream xxd.c SHA-256 verified (${TAG}, commit ${COMMIT})."
