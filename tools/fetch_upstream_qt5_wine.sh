#!/usr/bin/env bash
set -euo pipefail

# Project Monolith: Apex — Phase 16 Host Upstream Runtime Provisioner
# Run this script on an internet-connected Linux/WSL/macOS host to populate
# upstream Qt 5.15 LTS, selective Wine LGPL-2.1, and portable FOSS Windows apps
# (VLC 3.x, Firefox ESR, 7-Zip, Notepad++, SumatraPDF) into staging/ and
# re-master the Apex FAT32 disk images offline (no MSI installers required).

STAGE_ROOT="${1:-./upstream_stage}"
ARCH="${2:-amd64}"

mkdir -p "${STAGE_ROOT}/qt5" "${STAGE_ROOT}/wine" "${STAGE_ROOT}/apps"

cat <<EOF
[APEX UPSTREAM STAGER] Target directory: ${STAGE_ROOT} (arch=${ARCH})

Place downloaded/extracted upstream binaries into:
  1. ${STAGE_ROOT}/qt5/  : Qt5Core.dll, Qt5Gui.dll, Qt5Widgets.dll, Qt5Network.dll, qwindows.dll
                           (from Qt 5.15 LTS MinGW/MSVC Windows release)
  2. ${STAGE_ROOT}/wine/ : Selective LGPL-2.1 Wine PE DLLs listed in mergedcomponents/wine_tier_manifest.inf
  3. ${STAGE_ROOT}/apps/ : Portable FOSS Windows builds (VLC 3.x, Firefox ESR, 7-Zip, Notepad++)

Once populated, run:
  python3 tools/stage_compat_runtime.py \\
    --manifest mergedcomponents/wine_tier_manifest.inf \\
    --source-dir "${STAGE_ROOT}/qt5" \\
    --stage-dir "./build/staged_root" \\
    --out-json "./build/compat_stage_manifest.json" \\
    --out-header "./build/generated/apex_compat_manifest.h"
EOF
