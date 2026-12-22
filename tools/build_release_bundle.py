#!/usr/bin/env python3
"""
Apex OS (AMD64 Developer Preview) — VM Release Bundle Builder (Milestone 30 / M30-D06).

Produces a complete, self-contained, checksum-verified VM release bundle:
  - apex-os-v<VERSION>-amd64.iso            (GRUB2 3-entry boot ISO; default apex_mode=release)
  - apex-os-v<VERSION>-disk-template.img    (pristine 16 MiB MBR+FAT32 release runtime disk)
  - launch-apex-os.sh                   (tested Linux/POSIX QEMU launcher; spaces-in-paths safe)
  - launch-apex-os.bat                  (Windows convenience launcher; untested on Windows in CI)
  - QUICKSTART.md                       (end-user verify/extract/launch/DOC STUDIO guide)
  - LICENSE                             (MIT License)
  - THIRD_PARTY_LICENSES.md             (verbatim upstream provenance & license records)
  - NOTICES.txt                         (compact third-party attribution summary)
  - MANIFEST.json                       (provenance, SHA-256 inventory, release-vs-regression diff)
  - SHA256SUMS                          (sha256sum -c compatible manifest)

And packages the exact qualified directory into:
  - apex-os-v<VERSION>-amd64.tar.gz
  - apex-os-v<VERSION>-amd64.zip            (stdlib zipfile; preserves +x mode bits)
  - apex-os-v<VERSION>-SHA256SUMS.txt       (top-level asset & archive checksums)

Supports --self-test without requiring grub-mkrescue or qemu-system-x86_64.
"""

from __future__ import annotations

import argparse
import datetime as dt
import gzip
import hashlib
import json
import os
import shutil
import stat
import struct
import subprocess
import sys
import tarfile
import tempfile
import zipfile
from pathlib import Path

def _read_repo_version() -> str:
    vp = Path(__file__).resolve().parent.parent / "VERSION"
    ver = vp.read_text(encoding="utf-8").strip()
    if not ver:
        raise RuntimeError(f"Empty VERSION file at {vp}")
    return ver


VERSION = _read_repo_version()
BUNDLE_NAME = f"apex-os-v{VERSION}-amd64"
ISO_NAME = f"{BUNDLE_NAME}.iso"
DISK_NAME = f"apex-os-v{VERSION}-disk-template.img"
PART_OFFSET = 2048 * 512
DEFAULT_SOURCE_DATE_EPOCH = 1796515200  # 2026-12-06T00:00:00Z


def get_source_date_epoch() -> int:
    raw = os.environ.get("SOURCE_DATE_EPOCH", "").strip()
    if raw.isdigit():
        return int(raw)
    return DEFAULT_SOURCE_DATE_EPOCH


def load_payload_manifest(repo_root: Path) -> dict:
    mp = repo_root / "tools" / "release_payload_manifest.json"
    if not mp.is_file():
        raise RuntimeError(f"Missing versioned release payload manifest: {mp}")
    data = json.loads(mp.read_text(encoding="utf-8"))
    for key in (
        "schema_version",
        "manifest_version",
        "release_disk_files",
        "release_bundle_files",
        "iso_required_members",
        "dev_only_excluded_files",
        "qualification_forbidden_dirs",
    ):
        if key not in data:
            raise RuntimeError(f"Payload manifest missing required key '{key}'")
    return data


def validate_release_payload_manifest(
    payload_manifest: dict,
    version: str,
    disk_filenames: list[str],
    bundle_filenames: list[str],
    root_dirs: list[str] | None = None,
    integrated_mode: bool = False,
) -> None:
    expected_disk = sorted(f.upper() for f in payload_manifest["release_disk_files"])
    if integrated_mode:
        actual_disk = sorted(
            f.upper().rstrip("/")
            for f in disk_filenames
            if f.upper().rstrip("/") != "QT5"
        )
    else:
        actual_disk = sorted(f.upper() for f in disk_filenames)
    if actual_disk != expected_disk:
        missing = sorted(set(expected_disk) - set(actual_disk))
        extra = sorted(set(actual_disk) - set(expected_disk))
        raise RuntimeError(
            f"Fail-closed release_disk_files manifest violation: missing={missing} extra={extra}"
        )
    forbidden_dev = {f.upper() for f in payload_manifest["dev_only_excluded_files"]}
    leaked_dev = sorted(set(actual_disk) & forbidden_dev)
    if leaked_dev:
        raise RuntimeError(f"Fail-closed dev-only leak on release disk: {leaked_dev}")
    if root_dirs is not None:
        forbidden_dirs = {d.upper() for d in payload_manifest["qualification_forbidden_dirs"]}
        leaked_dirs = sorted({d.upper() for d in root_dirs} & forbidden_dirs)
        if leaked_dirs:
            raise RuntimeError(f"Fail-closed qualification dir leak on release disk: {leaked_dirs}")
    expected_bundle = sorted(
        f.replace("{VERSION}", version) for f in payload_manifest["release_bundle_files"]
    )
    if integrated_mode:
        expected_bundle = sorted(set(expected_bundle) | {"COPYING.LGPL-2.1", "COPYING.LGPL-3.0"})
    actual_bundle = sorted(bundle_filenames)
    if actual_bundle != expected_bundle:
        missing = sorted(set(expected_bundle) - set(actual_bundle))
        extra = sorted(set(actual_bundle) - set(expected_bundle))
        raise RuntimeError(
            f"Fail-closed release_bundle_files manifest violation: missing={missing} extra={extra}"
        )

MIT_LICENSE_TEXT = """\
MIT License

Copyright (c) 2025-2026 Apex OS Contributors (SEASONINREVERSES)

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
"""

NOTICES_TEXT = """\
Apex OS v__APEX_VERSION__ (AMD64 Developer Preview) — Third-Party Attribution Notices
=========================================================================

Apex OS itself is licensed under the MIT License (see LICENSE).

This VM release bundle incorporates the following unmodified, pinned upstream
components and free/open-source media assets. Full license texts, upstream
commit pins, and source SHA-256 digests are recorded in THIRD_PARTY_LICENSES.md.

1. md4c (MD2HTML.EXE) — v0.6.0
   Upstream : https://github.com/mity/md4c
   License  : MIT License (Copyright (c) 2016-2024 Martin Mitáš)
   Source   : Built unmodified (zero source patches) for x86_64-w64-mingw32.

2. zlib (MINIGZIP.EXE) — v1.3.2 (commit da607da)
   Upstream : https://github.com/madler/zlib
   License  : zlib License (Copyright (c) 1995-2024 Jean-loup Gailly and Mark Adler)
   Source   : Built unmodified (zero source patches) for x86_64-w64-mingw32.

3. xxd (XXD.EXE) — vim/vim v9.1.1616 (commit eeef7c77436a78cd27047b0f5fa6925d56de3cb0)
   Upstream : https://github.com/vim/vim (src/xxd/xxd.c)
   License  : Vim License (Juergen Weigert / Bram Moolenaar)
   Source   : Built unmodified (zero source patches) for x86_64-w64-mingw32.

4. DejaVu Fonts (compiled bitmap glyph pack)
   License  : Bitstream Vera Fonts License / Arev Fonts License / Public Domain

5. GNOME Adwaita Icons (compiled 16x16 and 24x24 ARGB icon pack)
   License  : LGPL-3.0 or CC BY-SA 3.0 (GNOME Project)

6. GNU GRUB — v2.14 (i386-pc BIOS bootloader stages & ISO El Torito image)
   Upstream : https://ftp.gnu.org/gnu/grub/grub-2.14.tar.xz
   License  : GPL-3.0-or-later (full license text included in COPYING.GPL-3.0)
   Source   : Built unmodified (zero source patches); SHA-256 and OpenPGP
              signature verified. Corresponding source tarball and .sig are
              required alongside distributed v0.4.5+ release binaries.

7. ReactOS null.c proof-port driver (third_party/imported/ros-null-drv/null.c)
   Upstream : https://github.com/reactos/reactos (commit 9425bc517909906e8299c99653e2558c618a48bd)
   License  : GPL-2.0-or-later (217 lines, unmodified in-tree with NOTICE.txt)

Note: Upstream Qt and Wine runtimes are NOT included in Apex OS v__APEX_VERSION__.
""".replace("__APEX_VERSION__", VERSION)

INTEGRATED_NOTICES_TEXT = NOTICES_TEXT.replace(
    f"Note: Upstream Qt and Wine runtimes are NOT included in Apex OS v{VERSION}.",
    """8. Upstream Wine 10.0 Selective Ring 3 PE64 DLLs (\\APEX\\QT5\\SHLWAPI.DLL, VERSION.DLL)
   Upstream : https://www.winehq.org/ (wine-10.0, commit 2e9cb99369e5ead9d7fe9836dcd43c05e42890bc)
   License  : LGPL-2.1-or-later (full license text included in COPYING.LGPL-2.1)
   Source   : Built offline as separate dynamically linked Ring 3 PE32+ DLLs.

9. Upstream ICU-Free Qt 5.15.2 (win64_mingw81) & MinGW-w64 8.1.0 Runtime (\\APEX\\QT5\\*)
   Upstream : https://code.qt.io/cgit/qt/qtbase.git (Qt 5.15.2 win64_mingw81)
   License  : LGPL-3.0-only OR GPL-2.0-only OR GPL-3.0-only (full license text included in
              COPYING.LGPL-3.0 and COPYING.GPL-3.0); MinGW-w64 runtime under GPL-3.0-or-later
              with GCC Runtime Library Exception 3.1 / MIT winpthreads.
   Linking  : Shipped as separate dynamically linked Ring 3 PE32+ DLLs preserving user relinking.

10. Apex OS Tier 2 PE64 OS DLLs (15 DLLs in \\APEX\\QT5\\)
   License  : MIT License (original Apex OS C11 implementations; see LICENSE).""",
)


DISK_README_BYTES = (
    f"Apex OS v{VERSION} (AMD64 Developer Preview)\r\n".encode("ascii")
    + b"Original and source-informed MIT NT-oriented 64-bit operating system.\r\n"
    b"\r\n"
    b"Featured application: \\APEX\\EXTM28.EXE (APEX DOC STUDIO)\r\n"
    b"Unmodified utilities: MD2HTML.EXE (md4c v0.6.0), MINIGZIP.EXE (zlib v1.3.2), XXD.EXE (vim v9.1.1616)\r\n"
    b"Sample input        : \\APEX\\M27DOC.MD (3,225 bytes)\r\n"
    b"Saved workspace     : \\M28\\ (created when you click Save C:\\M28 in DOC STUDIO)\r\n"
    b"\r\n"
    b"Launch DOC STUDIO from the desktop Start menu: APEX -> Doc Studio (PE64).\r\n"
)

GRUB_CFG_TEXT = """\
serial --unit=0 --speed=115200 --word=8 --parity=no --stop=1
terminal_input console serial
terminal_output console serial

set timeout=3
set default=0

menuentry "Apex OS v__APEX_VERSION__ (AMD64 Developer Preview)" --hotkey=r {
    multiboot /boot/apex_krnl64.elf apex_mode=release
    boot
}

menuentry "Apex OS v__APEX_VERSION__ (Diagnostic Serial Shell)" --hotkey=d {
    multiboot /boot/apex_krnl64.elf apex_mode=diag
    boot
}

menuentry "Apex OS v__APEX_VERSION__ (Internal Regression Mode)" --hotkey=t {
    multiboot /boot/apex_krnl64.elf apex_mode=test
    boot
}
""".replace("__APEX_VERSION__", VERSION)

LAUNCHER_SH = """\
#!/usr/bin/env bash
# Apex OS v__APEX_VERSION__ (AMD64 Developer Preview) — Tested QEMU Launcher (Linux / POSIX)
#
# Safety guarantees:
#   - Safe with directory and file paths containing spaces.
#   - Copies the pristine FAT32 disk template to a separate writable working disk.
#   - NEVER modifies or overwrites the pristine template image.
#   - NEVER silently overwrites an existing working disk.
#   - Requires both --reset-disk AND --force to replace an existing working disk.
unset BASH_ENV
set -euo pipefail

VERSION="__APEX_VERSION__"
SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"

ISO_PATH="${SCRIPT_DIR}/apex-os-v__APEX_VERSION__-amd64.iso"
TEMPLATE_DISK="${SCRIPT_DIR}/apex-os-v__APEX_VERSION__-disk-template.img"
WORK_DISK="${SCRIPT_DIR}/apex-os-work.img"
QEMU_BIN="${APEX_QEMU_BIN:-qemu-system-x86_64}"
MEMORY="256M"
DISPLAY_MODE="default"
HEADLESS=0
DIAG_HINT=0
RESET_DISK=0
FORCE_RESET=0
DRY_RUN=0
SERIAL_LOG=""
QMP_SOCK=""
DEBUG_EXIT=0
EXTRA_ARGS=()

usage() {
    cat << 'USAGE_EOF'
Usage: ./launch-apex-os.sh [OPTIONS]

Launch Apex OS v__APEX_VERSION__ (AMD64 Developer Preview) in QEMU using a separate
writable copy of the pristine FAT32 disk template.

Options:
  --work-disk PATH     Writable working disk path (default: <bundle>/apex-os-work.img)
  --iso PATH           Override boot ISO path
  --template PATH      Override pristine disk template path (read-only source)
  --memory SIZE        Guest RAM size (default: 256M)
  --display MODE       QEMU display backend (default, gtk, sdl, none)
  --headless           Boot without graphical display (-display none -vga none)
  --diag               Hint for Diagnostic Serial Shell (press 'd' at GRUB menu)
  --serial-log PATH    Mirror COM1 serial output to PATH (otherwise stdio)
  --qmp-sock PATH      Attach a QMP Unix socket at PATH
  --qemu BIN           Override qemu-system-x86_64 binary
  --reset-disk         Replace existing working disk from template (REQUIRES --force)
  --force              Confirm destructive --reset-disk replacement
  --dry-run            Prepare/check working disk and print QEMU command without booting
  --debug-exit         Attach isa-debug-exit device (for automated qualification)
  --extra-arg ARG      Append one raw argument to QEMU (repeatable)
  --version            Print version and exit
  -h, --help           Show this help message
USAGE_EOF
}

canon_path() {
    local p="$1"
    if command -v python3 >/dev/null 2>&1; then
        python3 -c 'import os, sys; print(os.path.realpath(sys.argv[1]))' "$p"
        return 0
    fi
    if command -v realpath >/dev/null 2>&1; then
        realpath -m "$p" 2>/dev/null || realpath "$p"
        return 0
    fi
    local dir base
    dir="$(dirname -- "$p")"
    base="$(basename -- "$p")"
    if [ -d "$dir" ]; then
        printf '%s/%s\\n' "$(cd -- "$dir" && pwd -P)" "$base"
    else
        printf '%s\\n' "$p"
    fi
}

while [ "$#" -gt 0 ]; do
    case "$1" in
        --work-disk)
            [ "$#" -ge 2 ] || { echo "[APEX ERROR] --work-disk requires a path" >&2; exit 2; }
            WORK_DISK="$2"; shift 2 ;;
        --iso)
            [ "$#" -ge 2 ] || { echo "[APEX ERROR] --iso requires a path" >&2; exit 2; }
            ISO_PATH="$2"; shift 2 ;;
        --template)
            [ "$#" -ge 2 ] || { echo "[APEX ERROR] --template requires a path" >&2; exit 2; }
            TEMPLATE_DISK="$2"; shift 2 ;;
        --memory)
            [ "$#" -ge 2 ] || { echo "[APEX ERROR] --memory requires a value (e.g. 256M)" >&2; exit 2; }
            MEMORY="$2"; shift 2 ;;
        --display)
            [ "$#" -ge 2 ] || { echo "[APEX ERROR] --display requires a backend" >&2; exit 2; }
            DISPLAY_MODE="$2"; shift 2 ;;
        --headless)
            HEADLESS=1; DISPLAY_MODE="none"; shift ;;
        --diag)
            DIAG_HINT=1; shift ;;
        --serial-log)
            [ "$#" -ge 2 ] || { echo "[APEX ERROR] --serial-log requires a path" >&2; exit 2; }
            SERIAL_LOG="$2"; shift 2 ;;
        --qmp-sock)
            [ "$#" -ge 2 ] || { echo "[APEX ERROR] --qmp-sock requires a path" >&2; exit 2; }
            QMP_SOCK="$2"; shift 2 ;;
        --qemu)
            [ "$#" -ge 2 ] || { echo "[APEX ERROR] --qemu requires a binary path or name" >&2; exit 2; }
            QEMU_BIN="$2"; shift 2 ;;
        --reset-disk)
            RESET_DISK=1; shift ;;
        --force)
            FORCE_RESET=1; shift ;;
        --dry-run)
            DRY_RUN=1; shift ;;
        --debug-exit)
            DEBUG_EXIT=1; shift ;;
        --extra-arg)
            [ "$#" -ge 2 ] || { echo "[APEX ERROR] --extra-arg requires an argument" >&2; exit 2; }
            EXTRA_ARGS+=("$2"); shift 2 ;;
        --version)
            echo "Apex OS v${VERSION} (AMD64 Developer Preview) launcher"
            exit 0 ;;
        -h|--help)
            usage; exit 0 ;;
        *)
            echo "[APEX ERROR] Unknown option: $1 (try --help)" >&2
            exit 2 ;;
    esac
done

# 1. Validate QEMU binary
if ! command -v "$QEMU_BIN" >/dev/null 2>&1; then
    echo "[APEX ERROR] QEMU binary not found: $QEMU_BIN" >&2
    echo "Install qemu-system-x86_64 (e.g. 'sudo apt install qemu-system-x86') or pass --qemu PATH." >&2
    exit 1
fi

# 2. Validate required release media
if [ ! -f "$ISO_PATH" ]; then
    echo "[APEX ERROR] Boot ISO not found: $ISO_PATH" >&2
    echo "Ensure the full apex-os-v${VERSION}-amd64 bundle was extracted cleanly." >&2
    exit 1
fi

if [ ! -f "$TEMPLATE_DISK" ]; then
    echo "[APEX ERROR] Pristine disk template not found: $TEMPLATE_DISK" >&2
    echo "Ensure the full apex-os-v${VERSION}-amd64 bundle was extracted cleanly." >&2
    exit 1
fi

# 3. Refuse to use the pristine template as the writable working disk
CANON_TMPL="$(canon_path "$TEMPLATE_DISK")"
CANON_WORK="$(canon_path "$WORK_DISK")"
if [ "$CANON_WORK" = "$CANON_TMPL" ]; then
    echo "[APEX ERROR] Refusing to use the pristine disk template as the writable working disk:" >&2
    echo "  $CANON_TMPL" >&2
    echo "Specify a separate path with --work-disk PATH." >&2
    exit 1
fi

# 4. Prepare or safely reuse the writable working disk
WORK_DIR="$(dirname -- "$WORK_DISK")"
mkdir -p -- "$WORK_DIR"

if [ -e "$WORK_DISK" ]; then
    if [ "$RESET_DISK" -eq 1 ]; then
        if [ "$FORCE_RESET" -ne 1 ]; then
            echo "[APEX ERROR] Refusing to overwrite existing working disk without --force:" >&2
            echo "  $CANON_WORK" >&2
            echo "Re-run with both --reset-disk --force if you intend to discard saved files." >&2
            exit 1
        fi
        cp -- "$TEMPLATE_DISK" "$WORK_DISK"
        chmod u+w -- "$WORK_DISK" 2>/dev/null || true
        echo "[APEX] Reset working disk from pristine template: $CANON_WORK"
    else
        echo "[APEX] Reusing existing working disk (not overwritten): $CANON_WORK"
    fi
else
    cp -- "$TEMPLATE_DISK" "$WORK_DISK"
    chmod u+w -- "$WORK_DISK" 2>/dev/null || true
    echo "[APEX] Created writable working disk copy: $CANON_WORK"
fi

echo "[APEX] Boot ISO          : $(canon_path "$ISO_PATH")"
echo "[APEX] Pristine template : $CANON_TMPL (read-only source, untouched)"
echo "[APEX] Working disk      : $CANON_WORK"
if [ "$DIAG_HINT" -eq 1 ]; then
    echo "[APEX] Diagnostic mode   : Press 'd' at the 3-second GRUB menu for the serial shell (apex_mode=diag)."
fi

# 5. Assemble QEMU command (safe against spaces in paths; escape commas for -drive)
ESC_WORK="${WORK_DISK//,/,,}"
ESC_ISO="${ISO_PATH//,/,,}"

CMD=(
    "$QEMU_BIN"
    -machine pc
    -cpu qemu64
    -m "$MEMORY"
    -no-reboot
    -boot d
    -drive "file=${ESC_WORK},format=raw,if=ide,index=0,media=disk"
    -drive "file=${ESC_ISO},media=cdrom,if=ide,index=2,readonly=on"
)

if [ "$HEADLESS" -eq 1 ]; then
    CMD+=(-vga none -display none)
else
    CMD+=(-vga std)
    if [ "$DISPLAY_MODE" != "default" ]; then
        CMD+=(-display "$DISPLAY_MODE")
    fi
fi

if [ -n "$SERIAL_LOG" ]; then
    CMD+=(-serial "file:${SERIAL_LOG}")
else
    CMD+=(-serial stdio)
fi

if [ -n "$QMP_SOCK" ]; then
    CMD+=(-qmp "unix:${QMP_SOCK},server,nowait")
fi

if [ "$DEBUG_EXIT" -eq 1 ]; then
    CMD+=(-device "isa-debug-exit,iobase=0xf4,iosize=0x04")
fi

if [ "${#EXTRA_ARGS[@]}" -gt 0 ]; then
    CMD+=("${EXTRA_ARGS[@]}")
fi

if [ "$DRY_RUN" -eq 1 ]; then
    printf '[APEX] Dry run command:'
    for tok in "${CMD[@]}"; do
        printf ' %q' "$tok"
    done
    printf '\\n'
    exit 0
fi

exec "${CMD[@]}"
""".replace("__APEX_VERSION__", VERSION)

LAUNCHER_BAT = """\
@echo off
REM Apex OS v__APEX_VERSION__ (AMD64 Developer Preview) — Windows QEMU Launcher
REM NOTE: Provided for convenience. Untested on a Windows host in automated CI;
REM       Linux x86_64 (launch-apex-os.sh) is the CI-qualified host environment.
setlocal EnableExtensions

set "SCRIPT_DIR=%~dp0"
if "%SCRIPT_DIR:~-1%"=="\\" set "SCRIPT_DIR=%SCRIPT_DIR:~0,-1%"

set "ISO_PATH=%SCRIPT_DIR%\\apex-os-v__APEX_VERSION__-amd64.iso"
set "TEMPLATE_DISK=%SCRIPT_DIR%\\apex-os-v__APEX_VERSION__-disk-template.img"
set "WORK_DISK=%SCRIPT_DIR%\\apex-os-work.img"
set "MEMORY=256M"
set "QEMU_BIN=qemu-system-x86_64"
set "RESET_DISK=0"
set "FORCE_RESET=0"

:parse_args
if "%~1"=="" goto done_args
if /I "%~1"=="--work-disk" (
    if "%~2"=="" (echo [APEX ERROR] --work-disk requires a path & exit /b 2)
    set "WORK_DISK=%~2"
    shift & shift & goto parse_args
)
if /I "%~1"=="--memory" (
    if "%~2"=="" (echo [APEX ERROR] --memory requires a value & exit /b 2)
    set "MEMORY=%~2"
    shift & shift & goto parse_args
)
if /I "%~1"=="--qemu" (
    if "%~2"=="" (echo [APEX ERROR] --qemu requires a path & exit /b 2)
    set "QEMU_BIN=%~2"
    shift & shift & goto parse_args
)
if /I "%~1"=="--reset-disk" (set "RESET_DISK=1" & shift & goto parse_args)
if /I "%~1"=="--force" (set "FORCE_RESET=1" & shift & goto parse_args)
if /I "%~1"=="--help" goto show_help
if /I "%~1"=="-h" goto show_help
echo [APEX ERROR] Unknown option: %~1
exit /b 2

:show_help
echo Usage: launch-apex-os.bat [--work-disk PATH] [--memory 256M] [--qemu PATH] [--reset-disk --force]
echo Note: Windows launcher is provided for convenience (untested on Windows host in CI).
exit /b 0

:done_args
where "%QEMU_BIN%" >nul 2>&1
if errorlevel 1 (
    if exist "C:\\Program Files\\qemu\\qemu-system-x86_64.exe" (
        set "QEMU_BIN=C:\\Program Files\\qemu\\qemu-system-x86_64.exe"
    ) else (
        echo [APEX ERROR] qemu-system-x86_64 not found in PATH or C:\\Program Files\\qemu\\.
        exit /b 1
    )
)

if not exist "%ISO_PATH%" (
    echo [APEX ERROR] Boot ISO not found: %ISO_PATH%
    exit /b 1
)
if not exist "%TEMPLATE_DISK%" (
    echo [APEX ERROR] Pristine disk template not found: %TEMPLATE_DISK%
    exit /b 1
)

for %%A in ("%TEMPLATE_DISK%") do set "CANON_TMPL=%%~fA"
for %%A in ("%WORK_DISK%") do set "CANON_WORK=%%~fA"
if /I "%CANON_WORK%"=="%CANON_TMPL%" (
    echo [APEX ERROR] Refusing to use pristine template as writable working disk: %CANON_TMPL%
    exit /b 1
)

if exist "%WORK_DISK%" (
    if "%RESET_DISK%"=="1" (
        if not "%FORCE_RESET%"=="1" (
            echo [APEX ERROR] Refusing to overwrite existing working disk without --force: %CANON_WORK%
            exit /b 1
        )
        copy /Y "%TEMPLATE_DISK%" "%WORK_DISK%" >nul
        echo [APEX] Reset working disk from pristine template: %CANON_WORK%
    ) else (
        echo [APEX] Reusing existing working disk: %CANON_WORK%
    )
) else (
    copy /Y "%TEMPLATE_DISK%" "%WORK_DISK%" >nul
    echo [APEX] Created writable working disk copy: %CANON_WORK%
)

echo [APEX] Pristine template : %CANON_TMPL% (untouched)
echo [APEX] Working disk      : %CANON_WORK%
"%QEMU_BIN%" -machine pc -cpu qemu64 -m %MEMORY% -no-reboot -boot d -vga std -drive "file=%WORK_DISK%,format=raw,if=ide,index=0,media=disk" -drive "file=%ISO_PATH%,media=cdrom,if=ide,index=2,readonly=on" -serial stdio
endlocal
""".replace("__APEX_VERSION__", VERSION)

QUICKSTART_MD = """\
# Apex OS v__APEX_VERSION__ — Quick Start (AMD64 Developer Preview)

**Release type:** Developer preview (VM image only — no bare-metal installer).  
**Tested host environment:** Linux `x86_64` with QEMU (`qemu-system-x86_64`). A Windows `.bat` launcher is included for convenience but is not tested on a Windows host in CI.

## 1. Verify your download

After extracting the archive, verify every file against `SHA256SUMS`:

```bash
sha256sum -c SHA256SUMS
```

Every line must print `OK`.

## 2. Launch Apex OS in QEMU

Install `qemu-system-x86_64` (for example `sudo apt install qemu-system-x86` on Debian/Ubuntu), then run:

```bash
./launch-apex-os.sh
```

What the launcher does:
- Copies `apex-os-v__APEX_VERSION__-disk-template.img` to a separate writable `apex-os-work.img` on first launch and prints its exact path.
- Never modifies `apex-os-v__APEX_VERSION__-disk-template.img`.
- Reuses your existing `apex-os-work.img` on subsequent boots so saved work persists.
- Handles directory paths containing spaces.
- To reset your working disk intentionally, run `./launch-apex-os.sh --reset-disk --force`.

At the 3-second GRUB menu, leave the default selection alone (`Apex OS v__APEX_VERSION__ (AMD64 Developer Preview)`). It boots directly to the graphical desktop — no setup wizard, no password prompt, and no automatic regression test writes.

## 3. Try the featured application (**APEX DOC STUDIO**)

1. Wait for the desktop (`APEX v__APEX_VERSION__` badge and clickable `HH:MM` UTC clock chip in the bottom-right taskbar).
2. Click **APEX** (bottom-left Start button).
3. Click **Doc Studio (PE64)** to launch `\\APEX\\EXTM28.EXE`.
4. Select the second preset row (`GFM+ZLIB+XXD`), click the tag box, and type a short note (for example `hello`).
5. Click **Run Pipeline** to run the three bundled unmodified C utilities over real blocking pipes:
   - `MD2HTML.EXE` (`md4c v0.6.0`, MIT) converts `\\APEX\\M27DOC.MD` (3,225 B) to HTML (`4,915 B`).
   - `MINIGZIP.EXE` (`zlib v1.3.2`, zlib) compresses HTML to gzip (`2,086 B`) and verifies round-trip decompression.
   - `XXD.EXE` (`vim v9.1.1616`, Vim) formats a 48-byte hex header preview (`204 B`).
6. Click **Save C:\\M28** to persist `DOC.HTM`, `DOC.GZ`, `HDR.HEX`, `NOTE.TXT`, and `STATE.TXT` to your writable FAT32 working disk.
7. Close DOC STUDIO with its `[X]` button.
8. Check the version surface anytime via **APEX → About v__APEX_VERSION__**.

## 4. Restart and verify persistence

1. Click **APEX → Exit to Serial** (or press `Esc` on the desktop).
2. Type `shutdown` at `apex64-krnl>` (or close the QEMU window after exiting the desktop).
3. Run `./launch-apex-os.sh` again — it reuses your existing `apex-os-work.img`.
4. Open **APEX → Doc Studio (PE64)** and click **Reopen Saved**.
5. DOC STUDIO reloads `C:\\M28\\*`, verifies sizes and IEEE CRC-32s against `STATE.TXT`, and restores your tag.

## 5. Diagnostic serial shell & troubleshooting

- **Desktop shortcuts & menus (v0.4.1+):** Right-click the desktop (or press `Menu` / `Shift+F10`) for the 6-item context menu (`Doc Studio`, `Clock & Date`, `Control Panel`, `Next Wallpaper`, `Toggle Grid`, `Refresh Desktop`). Click the taskbar `HH:MM` UTC chip for the analog/digital CMOS RTC Clock & stopwatch. Key combos: `Win` or `Ctrl+Esc` (toggle Start menu), `Alt+Tab` (cycle desktop shell windows; modal built-in and PE64 apps still block until closed), `Alt+F4` (close active window or send `WM_CLOSE` to PE64 apps), `Ctrl+Alt+Del` (security dialog with System Info, Clock, Exit to Serial, ACPI Reboot/Shutdown; sends `WM_CLOSE` if a PE64 app is focused).
- **Diagnostic boot:** Press `d` at the 3-second GRUB menu (`apex_mode=diag`) to reach `apex64-krnl>` without launching the desktop. Useful commands: `version`, `clock`, `release-check`, `ls`, `mem`, `disk`, `gui-release`, `shutdown`.
- **Headless host:** Run `./launch-apex-os.sh --headless` to boot straight to the serial console fallback.
- **Missing files on disk:** Boot checks 10 required runtime files under `\\APEX\\` and logs `[RELEASE64] MISSING path=...` on COM1 if any are missing. Reset your working disk with `--reset-disk --force` (discards saved files).
- **Demo built-ins:** Desktop shortcuts marked with `*` and Start menu items labeled `(Demo)` are simple in-kernel demo apps; networking uses a software loopback stub without live internet access.
- **Standalone i386 deprecation:** AMD64 is the sole actively developed kernel target. The standalone i386 kernel is frozen at `i386-freeze-v0.2.38c` (commit `42b154e`).
""".replace("__APEX_VERSION__", VERSION)

# Release disk contains ONLY the clean user-facing runtime & featured app files
RELEASE_EXTRA_SPECS = [
    ("KERNEL32.DLL", "KERNEL32.DLL", "Apex MIT PE32+ Win32 core DLL (108 exports)"),
    ("MSVCRT.DLL",   "MSVCRT.DLL",   "Apex MIT PE32+ C runtime DLL (159 exports)"),
    ("USER32.DLL",   "USER32.DLL",   "Apex MIT PE32+ window/input DLL (42 exports)"),
    ("GDI32.DLL",    "GDI32.DLL",    "Apex MIT PE32+ GDI/DIB DLL (53 exports, 2 PE sections)"),
    ("WS2_32.DLL",   "WS2_32.DLL",   "Apex MIT PE32+ Winsock2 networking DLL (27 exports)"),
    ("IPHLPAPI.DLL", "IPHLPAPI.DLL", "Apex MIT PE32+ IP Helper DLL (3 exports)"),
    ("SHELL32.DLL",  "SHELL32.DLL",  "Apex MIT PE32+ Win32 Shell DLL (8 exports)"),
    ("BCRYPT.DLL",   "BCRYPT.DLL",   "Apex MIT PE32+ CNG Cryptography DLL (8 exports)"),
    ("CRYPT32.DLL",  "CRYPT32.DLL",  "Apex MIT PE32+ Certificate/Crypto DLL (13 exports)"),
    ("NTDLL.DLL",    "NTDLL.DLL",    "Apex MIT PE32+ Native Runtime DLL (11 exports)"),
    ("ADVAPI32.DLL", "ADVAPI32.DLL", "Apex MIT PE32+ Registry/Security DLL (12 exports)"),
    ("APEXEXP.EXE",  "APEXEXP.EXE",  "Native Ring 3 File Explorer"),
    ("APEXTMGR.EXE", "APEXTMGR.EXE", "Native Ring 3 Task Manager"),
    ("APEXWEB.EXE",  "APEXWEB.EXE",  "Native Ring 3 HTTP/HTML Web Browser"),
    ("DISKPART.EXE", "DISKPART.EXE", "Native Ring 3 MBR/GPT Disk Partitioning & Formatting Utility"),
    ("EXTM28.EXE",   "EXTM28.EXE",   "Featured desktop app: APEX DOC STUDIO"),
    ("MD2HTML.EXE",  "MD2HTML.EXE",  "Unmodified upstream mity/md4c v0.6.0 (MIT)"),
    ("MINIGZIP.EXE", "MINIGZIP.EXE", "Unmodified upstream madler/zlib v1.3.2 (zlib)"),
    ("XXD.EXE",      "XXD.EXE",      "Unmodified upstream vim/vim v9.1.1616 (Vim)"),
]

# Items intentionally omitted from the pristine release disk (present on regression apex_disk64.img)
REGRESSION_ONLY_FILES = [
    "WIN32HEL.EXE",
    "M13FIX.TXT",
    "M16FIX.TXT",
    "M27DATA.BIN",
    "M27BAD.GZ",
    "EXTHELLO.EXE",
    "EXTMOD.DLL",
    "EXTFAIL.DLL",
    "EXTM12.EXE",
    "EXTM17A.DLL",
    "EXTM17F.DLL",
    "EXTM17.EXE",
    "EXTM18.EXE",
    "EXTM19.EXE",
    "EXTM19C.EXE",
    "EXTM20.EXE",
    "EXTM21.EXE",
    "EXTM23.EXE",
    "EXTM24.EXE",
    "EXTM24C.EXE",
    "EXTM25.EXE",
    "EXTM25C.EXE",
    "EXTM26.EXE",
    "EXTM27.EXE",
    "EXTM29.EXE",
    "EXTM29L.EXE",
    "EXTCKSUM.EXE",
]


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1024 * 1024), b""):
            h.update(chunk)
    return h.hexdigest()


def run_cmd_capture(argv: list[str]) -> str:
    try:
        r = subprocess.run(argv, capture_output=True, text=True, timeout=10)
        if r.returncode == 0:
            return r.stdout.splitlines()[0].strip() if r.stdout.strip() else "ok"
    except Exception:
        pass
    return "unavailable"


def get_git_commit(repo_root: Path) -> str:
    env_sha = os.environ.get("GITHUB_SHA", "").strip()
    if env_sha:
        return env_sha
    try:
        r = subprocess.run(
            ["git", "-C", str(repo_root), "rev-parse", "HEAD"],
            capture_output=True,
            text=True,
            timeout=5,
        )
        if r.returncode == 0 and r.stdout.strip():
            return r.stdout.strip()
    except Exception:
        pass
    return "uncommitted-local"


def list_fat32_apex_entries(disk_path: Path) -> list[str]:
    if not shutil.which("mdir"):
        return []
    r = subprocess.run(
        ["mdir", "-b", "-i", f"{disk_path}@@{PART_OFFSET}", "::/APEX"],
        capture_output=True,
        text=True,
    )
    if r.returncode != 0:
        return []
    names = []
    for ln in r.stdout.splitlines():
        s = ln.strip()
        if s.startswith("::/APEX/"):
            names.append(s[len("::/APEX/"):].upper())
    return sorted(names)


def verify_fsck_fat(disk_path: Path, require: bool) -> str:
    fsck_bin = shutil.which("fsck.fat") or ("/usr/sbin/fsck.fat" if Path("/usr/sbin/fsck.fat").is_file() else None)
    if not fsck_bin:
        if require:
            raise RuntimeError("fsck.fat not found (--require-fsck specified)")
        return "skipped (fsck.fat unavailable on host)"
    with tempfile.TemporaryDirectory(prefix="apex_m30_fsck_") as td:
        part_img = Path(td) / "part1.img"
        with disk_path.open("rb") as src, part_img.open("wb") as dst:
            src.seek(PART_OFFSET)
            shutil.copyfileobj(src, dst, 1024 * 1024)
        res = subprocess.run([fsck_bin, "-n", str(part_img)], capture_output=True, text=True)
        if res.returncode != 0:
            raise RuntimeError(f"fsck.fat -n FAILED on {disk_path}:\n{res.stdout}\n{res.stderr}")
        summary = [ln.strip().replace(str(part_img), "part1.img") for ln in res.stdout.splitlines() if "files," in ln]
        return summary[-1] if summary else "clean"


def resolve_grub_mkrescue(repo_root: Path | None = None) -> str | None:
    if repo_root is not None:
        pinned = repo_root / "third_party" / "grub-2.14-prefix" / "bin" / "grub-mkrescue"
        if pinned.is_file() and os.access(pinned, os.X_OK):
            return str(pinned)
    return shutil.which("grub-mkrescue")


def build_iso(kernel_elf: Path, out_iso: Path, repo_root: Path | None = None) -> None:
    mkrescue = resolve_grub_mkrescue(repo_root)
    if not mkrescue:
        raise RuntimeError("grub-mkrescue not found in pinned prefix or PATH")
    sde = get_source_date_epoch()
    iso_date = dt.datetime.fromtimestamp(sde, tz=dt.timezone.utc).strftime("%Y%m%d%H%M%S00")
    with tempfile.TemporaryDirectory(prefix="apex_m30_iso_") as td:
        iso_root = Path(td) / "isodir"
        grub_dir = iso_root / "boot" / "grub"
        grub_dir.mkdir(parents=True, exist_ok=True)
        shutil.copy2(kernel_elf, iso_root / "boot" / "apex_krnl64.elf")
        (grub_dir / "grub.cfg").write_text(GRUB_CFG_TEXT, encoding="utf-8")
        for p in sorted(iso_root.rglob("*")):
            os.utime(p, (sde, sde))
        os.utime(iso_root, (sde, sde))
        env = os.environ.copy()
        env["SOURCE_DATE_EPOCH"] = str(sde)
        env["TZ"] = "UTC"
        env["LC_ALL"] = "C"
        res = subprocess.run(
            [
                mkrescue,
                "-o", str(out_iso),
                str(iso_root),
                "--",
                "-volume_date", "uuid", iso_date,
                "-volume_date", "all_file_dates", f"={sde}",
            ],
            capture_output=True,
            text=True,
            env=env,
        )
        if res.returncode != 0 or not out_iso.is_file() or out_iso.stat().st_size == 0:
            raise RuntimeError(f"grub-mkrescue failed (rc={res.returncode}):\n{res.stderr}")


def write_checksums(directory: Path, filenames: list[str], out_path: Path) -> dict[str, str]:
    digests: dict[str, str] = {}
    lines: list[str] = []
    for name in sorted(filenames):
        p = directory / name
        digest = sha256_file(p)
        digests[name] = digest
        lines.append(f"{digest}  {name}\n")
    out_path.write_text("".join(lines), encoding="utf-8")
    return digests


def verify_checksums_file(checksum_path: Path, base_dir: Path) -> int:
    lines = [ln.rstrip("\n") for ln in checksum_path.read_text(encoding="utf-8").splitlines() if ln.strip()]
    if not lines:
        raise AssertionError(f"Empty checksum file: {checksum_path}")
    for ln in lines:
        parts = ln.split("  ", 1)
        if len(parts) != 2:
            raise AssertionError(f"Malformed checksum line: {ln!r}")
        expected, rel = parts
        target = base_dir / rel
        if not target.is_file():
            raise AssertionError(f"Missing checksummed file: {target}")
        actual = sha256_file(target)
        if actual != expected:
            raise AssertionError(f"SHA-256 mismatch for {rel}: got {actual}, expected {expected}")
    return len(lines)


def create_tar_gz(bundle_dir: Path, out_tar: Path) -> None:
    root_name = bundle_dir.name
    sde = get_source_date_epoch()

    def _norm(ti: tarfile.TarInfo) -> tarfile.TarInfo:
        ti.uid = 0
        ti.gid = 0
        ti.uname = ""
        ti.gname = ""
        ti.mtime = sde
        if ti.isfile():
            ti.mode = 0o755 if (ti.mode & 0o111) else 0o644
        elif ti.isdir():
            ti.mode = 0o755
        return ti

    with out_tar.open("wb") as raw_f:
        with gzip.GzipFile(filename="", mode="wb", fileobj=raw_f, compresslevel=6, mtime=sde) as gz_f:
            with tarfile.open(fileobj=gz_f, mode="w", format=tarfile.PAX_FORMAT) as tf:
                for p in sorted(bundle_dir.rglob("*")):
                    rel = p.relative_to(bundle_dir)
                    arcname = f"{root_name}/{rel.as_posix()}"
                    tf.add(p, arcname=arcname, recursive=False, filter=_norm)


def create_zip(bundle_dir: Path, out_zip: Path) -> None:
    root_name = bundle_dir.name
    with zipfile.ZipFile(out_zip, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=6) as zf:
        for p in sorted(bundle_dir.rglob("*")):
            if not p.is_file():
                continue
            rel = p.relative_to(bundle_dir)
            arcname = f"{root_name}/{rel.as_posix()}"
            st = p.stat()
            zi = zipfile.ZipInfo(arcname, date_time=(2026, 12, 6, 0, 0, 0))
            zi.create_system = 3  # Unix permissions preserved
            mode = stat.S_IFREG | (0o755 if (st.st_mode & 0o111) else 0o644)
            zi.external_attr = mode << 16
            zi.compress_type = zipfile.ZIP_DEFLATED
            zf.writestr(zi, p.read_bytes())


def _mkfs_fat_supports_invariant() -> bool:
    try:
        r = subprocess.run(["mkfs.fat", "--help"], capture_output=True, text=True, timeout=5)
        return "--invariant" in (r.stdout + r.stderr)
    except Exception:
        return False


def list_fat32_root_dirs(disk_path: Path) -> list[str]:
    if not shutil.which("mdir"):
        return []
    r = subprocess.run(
        ["mdir", "-b", "-i", f"{disk_path}@@{PART_OFFSET}", "::/"],
        capture_output=True,
        text=True,
    )
    if r.returncode != 0:
        return []
    dirs = []
    for ln in r.stdout.splitlines():
        s = ln.strip()
        if s.startswith("::/") and s.endswith("/"):
            dirs.append(s[len("::/"):].rstrip("/").upper())
    return sorted(dirs)


def build_integrated_fat32_disk(
    base_disk: Path,
    out_disk: Path,
    disk_size_mib: int,
    wine_dlls_dir: Path | None,
    tier2_dlls_dir: Path | None,
    qt_bundle_dir: Path | None,
) -> list[dict]:
    r"""Master a deterministic MBR+FAT32 disk of disk_size_mib MiB with verbatim \APEX\ + \APEX\QT5\."""
    if disk_size_mib < 64:
        raise ValueError(f"Integrated disk_size_mib must be >= 64, got {disk_size_mib}")
    total_bytes = disk_size_mib * 1024 * 1024
    part_start_lba = PART_OFFSET // 512
    total_sectors = total_bytes // 512
    part_sectors = total_sectors - part_start_lba

    with out_disk.open("wb") as f:
        f.truncate(total_bytes)
        mbr = bytearray(512)
        struct.pack_into(
            "<B3sB3sII",
            mbr,
            446,
            0x80,
            b"\x00\x00\x00",
            0x0C,
            b"\x00\x00\x00",
            part_start_lba,
            part_sectors,
        )
        mbr[510] = 0x55
        mbr[511] = 0xAA
        f.seek(0)
        f.write(mbr)

    with tempfile.TemporaryDirectory(prefix="apex_m51_fat32_") as td:
        tdp = Path(td)
        part_img = tdp / "part1.fat32"
        with part_img.open("wb") as pf:
            pf.truncate(part_sectors * 512)
        mkfs_cmd = ["mkfs.fat", "-F", "32", "-s", "8", "-i", "41504558", "-n", "APEXOS"]
        if _mkfs_fat_supports_invariant():
            mkfs_cmd.append("--invariant")
        mkfs_cmd.append(str(part_img))
        subprocess.run(mkfs_cmd, check=True, capture_output=True, text=True)

        with out_disk.open("r+b") as df, part_img.open("rb") as pf:
            df.seek(PART_OFFSET)
            shutil.copyfileobj(pf, df, length=1024 * 1024)

        # Extract core \APEX\ from base_disk and copy verbatim into out_disk
        tmp_apex = tdp / "apex_extract"
        tmp_apex.mkdir(parents=True, exist_ok=True)
        subprocess.run(
            ["mcopy", "-s", "-i", f"{base_disk}@@{PART_OFFSET}", "::/APEX", str(tmp_apex)],
            check=True,
            capture_output=True,
            text=True,
        )
        img_spec = f"{out_disk}@@{PART_OFFSET}"
        subprocess.run(
            ["mcopy", "-s", "-i", img_spec, str(tmp_apex / "APEX"), "::/"],
            check=True,
            capture_output=True,
            text=True,
        )

    img_spec = f"{out_disk}@@{PART_OFFSET}"
    subprocess.run(["mmd", "-D", "o", "-i", img_spec, "::/APEX/QT5"], check=True, capture_output=True, text=True)

    created_subdirs: set[str] = set()
    staged_entries: list[dict] = []

    def _ensure_subdir(rel_parent: str) -> None:
        if not rel_parent or rel_parent == ".":
            return
        acc = ""
        for part in rel_parent.split("/"):
            acc = f"{acc}/{part}" if acc else part
            if acc not in created_subdirs:
                subprocess.run(
                    ["mmd", "-D", "o", "-i", img_spec, f"::/APEX/QT5/{acc}"],
                    check=True,
                    capture_output=True,
                    text=True,
                )
                created_subdirs.add(acc)

    if qt_bundle_dir is not None:
        if not qt_bundle_dir.is_dir():
            raise RuntimeError(f"Missing qt_bundle_dir: {qt_bundle_dir}")
        for fp in sorted(qt_bundle_dir.rglob("*")):
            if not fp.is_file():
                continue
            rel = fp.relative_to(qt_bundle_dir).as_posix()
            _ensure_subdir(fp.relative_to(qt_bundle_dir).parent.as_posix())
            subprocess.run(
                ["mcopy", "-o", "-i", img_spec, str(fp), f"::/APEX/QT5/{rel}"],
                check=True,
                capture_output=True,
                text=True,
            )
            staged_entries.append({
                "path": "\\APEX\\QT5\\" + rel.replace("/", "\\"),
                "size": fp.stat().st_size,
                "sha256": sha256_file(fp),
                "source_group": "upstream_qt_5_15_2_mingw81",
            })

    for group_name, extra_dir in (
        ("upstream_wine_10_0", wine_dlls_dir),
        ("apex_tier2_mit", tier2_dlls_dir),
    ):
        if extra_dir is None:
            continue
        if not extra_dir.is_dir():
            raise RuntimeError(f"Missing runtime DLL directory ({group_name}): {extra_dir}")
        seen_names: set[str] = set()
        for dll in sorted(list(extra_dir.glob("*.DLL")) + list(extra_dir.glob("*.dll"))):
            if dll.name.upper() in seen_names:
                continue
            seen_names.add(dll.name.upper())
            subprocess.run(
                ["mcopy", "-o", "-i", img_spec, str(dll), f"::/APEX/QT5/{dll.name}"],
                check=True,
                capture_output=True,
                text=True,
            )
            staged_entries.append({
                "path": f"\\APEX\\QT5\\{dll.name}",
                "size": dll.stat().st_size,
                "sha256": sha256_file(dll),
                "source_group": group_name,
            })

    return staged_entries


def build_bundle(
    repo_root: Path,
    build_dir: Path,
    out_dir: Path,
    require_fsck: bool = True,
    mock_iso_bytes: bytes | None = None,
    mock_disk_bytes: bytes | None = None,
    disk_size_mib: int = 16,
    wine_dlls_dir: Path | None = None,
    tier2_dlls_dir: Path | None = None,
    qt_bundle_dir: Path | None = None,
) -> dict:
    integrated_mode = (disk_size_mib > 16) or any(
        d is not None for d in (wine_dlls_dir, tier2_dlls_dir, qt_bundle_dir)
    )
    effective_disk_mib = disk_size_mib if (not integrated_mode or disk_size_mib >= 64) else 512
    out_dir.mkdir(parents=True, exist_ok=True)
    bundle_dir = out_dir / BUNDLE_NAME
    if bundle_dir.exists():
        shutil.rmtree(bundle_dir)
    bundle_dir.mkdir(parents=True, exist_ok=True)

    iso_path = bundle_dir / ISO_NAME
    disk_path = bundle_dir / DISK_NAME

    if mock_iso_bytes is not None:
        iso_path.write_bytes(mock_iso_bytes)
    else:
        kernel_elf = build_dir / "apex_krnl64.elf"
        if not kernel_elf.is_file():
            raise RuntimeError(f"Missing kernel ELF: {kernel_elf}")
        build_iso(kernel_elf, iso_path, repo_root=repo_root)

    disk_readme_tmp: Path | None = None
    disk_entries_built: list[dict] = []
    integrated_entries_built: list[dict] = []
    if mock_disk_bytes is not None:
        disk_path.write_bytes(mock_disk_bytes)
        fsck_status = "mock-disk"
    else:
        native_exe = build_dir / "native_hello64.exe"
        system_hiv = build_dir / "SYSTEM.HIV"
        cmd_exe = (build_dir / "CMD.EXE") if (build_dir / "CMD.EXE").is_file() else (build_dir / "cmd64.exe")
        gui_exe = build_dir / "guiapp64.exe"
        doc_fix = repo_root / "apps" / "ext_compat" / "m27_doc.md"
        for req in (native_exe, system_hiv, cmd_exe, gui_exe, doc_fix):
            if not req.is_file():
                raise RuntimeError(f"Missing required build artifact: {req}")

        extra_args: list[str] = []
        disk_entries_built.extend([
            {"path": "\\APEX\\NATIVE.EXE", "size": native_exe.stat().st_size, "sha256": sha256_file(native_exe), "role": "Native Ring 3 smoke executable"},
            {"path": "\\APEX\\SYSTEM.HIV", "size": system_hiv.stat().st_size, "sha256": sha256_file(system_hiv), "role": "Binary APXH v1 registry hive"},
            {"path": "\\APEX\\CMD.EXE",    "size": cmd_exe.stat().st_size,    "sha256": sha256_file(cmd_exe),    "role": "64-bit Ring 3 command prompt"},
            {"path": "\\APEX\\GUIAPP.EXE", "size": gui_exe.stat().st_size,    "sha256": sha256_file(gui_exe),    "role": "64-bit Ring 3 GUI sample"},
            {"path": "\\APEX\\README.TXT", "size": len(DISK_README_BYTES),    "sha256": hashlib.sha256(DISK_README_BYTES).hexdigest(), "role": "Release disk readme"},
        ])
        for fat_name, src_name, role in RELEASE_EXTRA_SPECS:
            sp = build_dir / src_name
            if not sp.is_file():
                raise RuntimeError(f"Missing required PE32+ release binary: {sp}")
            extra_args.extend(["--extra", f"{fat_name}={sp}"])
            disk_entries_built.append({
                "path": f"\\APEX\\{fat_name}",
                "size": sp.stat().st_size,
                "sha256": sha256_file(sp),
                "role": role,
            })
        extra_args.extend(["--extra", f"M27DOC.MD={doc_fix}"])
        disk_entries_built.append({
            "path": "\\APEX\\M27DOC.MD",
            "size": doc_fix.stat().st_size,
            "sha256": sha256_file(doc_fix),
            "role": "Bundled sample Markdown input for APEX DOC STUDIO",
        })

        integrated_entries_built: list[dict] = []
        with tempfile.TemporaryDirectory(prefix="apex_m30_readme_") as td:
            tdp = Path(td)
            disk_readme_tmp = tdp / "README.TXT"
            disk_readme_tmp.write_bytes(DISK_README_BYTES)
            mkdisk_target = (tdp / "base_16mib.img") if integrated_mode else disk_path
            cmd = [
                sys.executable,
                str(repo_root / "tools" / "mkdisk.py"),
                str(native_exe),
                str(system_hiv),
                str(mkdisk_target),
                str(cmd_exe),
                str(gui_exe),
                "--readme-file",
                str(disk_readme_tmp),
            ] + extra_args
            subprocess.run(cmd, check=True)
            if integrated_mode:
                integrated_entries_built = build_integrated_fat32_disk(
                    base_disk=mkdisk_target,
                    out_disk=disk_path,
                    disk_size_mib=effective_disk_mib,
                    wine_dlls_dir=wine_dlls_dir,
                    tier2_dlls_dir=tier2_dlls_dir,
                    qt_bundle_dir=qt_bundle_dir,
                )
        fsck_status = verify_fsck_fat(disk_path, require=require_fsck)

    # Write launchers, quickstart, and legal files
    sh_path = bundle_dir / "launch-apex-os.sh"
    sh_path.write_text(LAUNCHER_SH, encoding="utf-8", newline="\n")
    sh_path.chmod(0o755)

    bat_path = bundle_dir / "launch-apex-os.bat"
    bat_path.write_text(LAUNCHER_BAT.replace("\n", "\r\n"), encoding="utf-8")

    (bundle_dir / "QUICKSTART.md").write_text(QUICKSTART_MD, encoding="utf-8", newline="\n")

    repo_lic = repo_root / "LICENSE"
    if repo_lic.is_file():
        shutil.copy2(repo_lic, bundle_dir / "LICENSE")
    else:
        (bundle_dir / "LICENSE").write_text(MIT_LICENSE_TEXT, encoding="utf-8", newline="\n")

    tp_lic = repo_root / "THIRD_PARTY_LICENSES.md"
    if tp_lic.is_file():
        shutil.copy2(tp_lic, bundle_dir / "THIRD_PARTY_LICENSES.md")
    else:
        raise RuntimeError(f"Missing THIRD_PARTY_LICENSES.md at {tp_lic}")

    for req_lic in ("COPYING.GPL-3.0", "COPYING.GPL-2.0", "COPYING.MPL-2.0"):
        lp = repo_root / req_lic
        if lp.is_file():
            shutil.copy2(lp, bundle_dir / req_lic)
        else:
            raise RuntimeError(f"Missing {req_lic} at {lp}")

    extra_license_files: list[str] = []
    if integrated_mode:
        for lic_name in ("COPYING.LGPL-2.1", "COPYING.LGPL-3.0"):
            lp = repo_root / lic_name
            if not lp.is_file():
                raise RuntimeError(f"Missing {lic_name} required for integrated bundle at {lp}")
            shutil.copy2(lp, bundle_dir / lic_name)
            extra_license_files.append(lic_name)
        (bundle_dir / "NOTICES.txt").write_text(INTEGRATED_NOTICES_TEXT, encoding="utf-8", newline="\n")
    else:
        (bundle_dir / "NOTICES.txt").write_text(NOTICES_TEXT, encoding="utf-8", newline="\n")

    payload_manifest = load_payload_manifest(repo_root)
    rel_names = list_fat32_apex_entries(disk_path) if mock_disk_bytes is None else list(payload_manifest["release_disk_files"])
    root_dirs = list_fat32_root_dirs(disk_path) if mock_disk_bytes is None else ["APEX"]
    omitted_from_release = sorted(payload_manifest["dev_only_excluded_files"])
    release_only = []

    core_files = [
        ISO_NAME,
        DISK_NAME,
        "launch-apex-os.sh",
        "launch-apex-os.bat",
        "QUICKSTART.md",
        "LICENSE",
        "COPYING.GPL-2.0",
        "COPYING.GPL-3.0",
        "COPYING.MPL-2.0",
        "THIRD_PARTY_LICENSES.md",
        "NOTICES.txt",
    ] + extra_license_files
    file_records = []
    for name in sorted(core_files):
        fp = bundle_dir / name
        file_records.append({
            "name": name,
            "size_bytes": fp.stat().st_size,
            "sha256": sha256_file(fp),
        })

    manifest = {
        "schema_version": 1,
        "product": "Apex OS",
        "version": VERSION,
        "release_type": "AMD64 Developer Preview",
        "github_release_class": "prerelease",
        "architecture": "amd64 (x86-64)",
        "license": "MIT",
        "git_commit": get_git_commit(repo_root),
        "built_utc": dt.datetime.fromtimestamp(get_source_date_epoch(), tz=dt.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
        "payload_manifest_version": payload_manifest["manifest_version"],
        "m29_starting_baseline": {
            "tag": "v0.4.0-rc1",
            "commit": "1a9725d",
            "ci_run": "https://github.com/SEASONINREVERSES/apex-os/actions/runs/47635646610",
            "result": "28 passed, 2 skipped, 0 failed",
        },
        "i386_frozen_baseline": {
            "status": "deprecated-standalone-kernel",
            "tag": "i386-freeze-v0.2.38c",
            "commit": "42b154ea93884e05ad7ede6e60aeb91dc2568467",
            "preservation_repo_expected": "https://github.com/SEASONINREVERSES/apex-os-i386",
        },
        "tested_vm_configuration": {
            "host_environment_qualified": "Linux x86_64 (Ubuntu CI runner)",
            "windows_launcher_status": "Provided for convenience; untested on Windows host in CI",
            "hypervisor": "QEMU (qemu-system-x86_64)",
            "machine": "pc",
            "cpu": "qemu64",
            "memory": "256M",
            "video": "std (BGA 800x600x32 linear framebuffer)",
            "storage_disk": f"IDE index=0 raw {effective_disk_mib} MiB MBR+FAT32 (writable copy of pristine template)",
            "storage_cdrom": "IDE index=2 read-only Multiboot v1 GRUB2 ISO",
            "serial": "COM1 115200 8N1",
            "grub_boot_entries": [
                {"index": 0, "hotkey": "r", "cmdline": "apex_mode=release", "default": True,  "description": "Direct interactive desktop (non-destructive, skips OOBE/logon)"},
                {"index": 1, "hotkey": "d", "cmdline": "apex_mode=diag",    "default": False, "description": "Non-destructive diagnostic serial shell"},
                {"index": 2, "hotkey": "t", "cmdline": "apex_mode=test",    "default": False, "description": "Internal regression mode (requires regression disk image)"},
            ],
        },
        "host_tools": {
            "python3": sys.version.split()[0],
            "gcc": run_cmd_capture(["gcc", "--version"]),
            "grub_mkrescue": run_cmd_capture([resolve_grub_mkrescue(repo_root) or "grub-mkrescue", "--version"]),
            "qemu_system_x86_64": run_cmd_capture(["qemu-system-x86_64", "--version"]),
            "fsck_fat_template_check": fsck_status,
        },
        "release_disk_template": {
            "filename": DISK_NAME,
            "size_bytes": disk_path.stat().st_size,
            "sha256": sha256_file(disk_path),
            "partition_offset_bytes": PART_OFFSET,
            "filesystem": "FAT32 (MBR partition 1, 8.3 filenames)",
            "fsck_fat_status": fsck_status,
            "required_runtime_files_checked_at_boot": 10,
            "entries": disk_entries_built,
            "readme_diff_from_regression": f"Release disk writes honest v{VERSION} README.TXT; regression disk keeps legacy README.TXT layout.",
            "omitted_regression_only_files": omitted_from_release,
            "release_only_files": release_only,
        },
        "integrated_runtime": {
            "enabled": integrated_mode,
            "disk_size_mib": effective_disk_mib,
            "qt5_dir": "\\APEX\\QT5" if integrated_mode else None,
            "entry_count": len(integrated_entries_built),
            "entries": integrated_entries_built,
        },
        "bundle_files": file_records,
    }

    manifest_path = bundle_dir / "MANIFEST.json"
    manifest_path.write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8", newline="\n")

    all_bundle_files = core_files + ["MANIFEST.json"]
    checksums_path = bundle_dir / "SHA256SUMS"
    write_checksums(bundle_dir, all_bundle_files, checksums_path)

    # Fail-closed check against versioned release payload manifest
    validate_release_payload_manifest(
        payload_manifest,
        VERSION,
        rel_names,
        [p.name for p in bundle_dir.iterdir() if p.is_file()],
        root_dirs=root_dirs,
        integrated_mode=integrated_mode,
    )

    # Package tar.gz and zip
    tar_path = out_dir / f"{BUNDLE_NAME}.tar.gz"
    zip_path = out_dir / f"{BUNDLE_NAME}.zip"
    create_tar_gz(bundle_dir, tar_path)
    create_zip(bundle_dir, zip_path)

    # Copy standalone media sidecars for optional direct download / parity checks
    standalone_iso = out_dir / ISO_NAME
    standalone_disk = out_dir / DISK_NAME
    shutil.copy2(iso_path, standalone_iso)
    shutil.copy2(disk_path, standalone_disk)

    top_sums_path = out_dir / f"apex-os-v{VERSION}-SHA256SUMS.txt"
    top_digests = write_checksums(
        out_dir,
        [tar_path.name, zip_path.name, ISO_NAME, DISK_NAME],
        top_sums_path,
    )

    return {
        "bundle_dir": str(bundle_dir),
        "tar_gz": str(tar_path),
        "zip": str(zip_path),
        "iso": str(standalone_iso),
        "disk_template": str(standalone_disk),
        "top_sums": str(top_sums_path),
        "digests": top_digests,
        "fsck_status": fsck_status,
    }


def run_self_test(repo_root: Path) -> int:
    """Offline self-test covering packaging, checksums, zip/tar parity, spaces in paths, and launcher guards."""
    with tempfile.TemporaryDirectory(prefix="apex_m30_bundle_st_") as td:
        tdp = Path(td)
        out_dir = tdp / "dist"
        mock_iso = b"APEX_MOCK_ISO_V040_" + os.urandom(2048)
        mock_disk = b"APEX_MOCK_DISK_TEMPLATE_" + os.urandom(4096)

        info = build_bundle(
            repo_root=repo_root,
            build_dir=tdp,
            out_dir=out_dir,
            require_fsck=False,
            mock_iso_bytes=mock_iso,
            mock_disk_bytes=mock_disk,
        )

        # 1. Verify top-level SHA256SUMS
        n_top = verify_checksums_file(Path(info["top_sums"]), out_dir)
        assert n_top == 4, f"Expected 4 top-level checksums, got {n_top}"

        # 2. Extract .tar.gz into a directory whose path contains spaces
        space_tar_dir = tdp / f"Apex OS Test Dir v{VERSION} (tar)"
        space_tar_dir.mkdir()
        with tarfile.open(info["tar_gz"], "r:gz") as tf:
            tf.extractall(space_tar_dir)
        extracted_tar = space_tar_dir / BUNDLE_NAME
        n_inner = verify_checksums_file(extracted_tar / "SHA256SUMS", extracted_tar)
        assert n_inner == 12, f"Expected 12 inner checksums, got {n_inner}"

        # 3. Extract .zip into a directory with spaces and verify exact byte parity + +x bit
        space_zip_dir = tdp / f"Apex OS Test Dir v{VERSION} (zip)"
        space_zip_dir.mkdir()
        with zipfile.ZipFile(info["zip"], "r") as zf:
            sh_info = zf.getinfo(f"{BUNDLE_NAME}/launch-apex-os.sh")
            unix_mode = (sh_info.external_attr >> 16) & 0o777
            assert unix_mode == 0o755, f"Expected 0755 in zip, got {oct(unix_mode)}"
            zf.extractall(space_zip_dir)
        extracted_zip = space_zip_dir / BUNDLE_NAME
        verify_checksums_file(extracted_zip / "SHA256SUMS", extracted_zip)

        # 4. Syntax-check launcher script
        r_syn = subprocess.run(["bash", "-n", str(extracted_tar / "launch-apex-os.sh")], capture_output=True, text=True)
        assert r_syn.returncode == 0, f"bash -n failed: {r_syn.stderr}"

        # 5. Create a fake qemu-system-x86_64 wrapper (note: noexec-safe via bash path in test? use /bin/true!)
        fake_qemu = "/bin/true"
        launcher = str(extracted_tar / "launch-apex-os.sh")
        tmpl = extracted_tar / DISK_NAME
        tmpl_sha_before = sha256_file(tmpl)

        # 5a. Missing QEMU binary refused
        r = subprocess.run(["bash", launcher, "--qemu", "nonexistent_qemu_binary_xyz", "--dry-run"], capture_output=True, text=True)
        assert r.returncode != 0 and "not found" in r.stderr.lower(), f"Missing QEMU not rejected: {r.stderr}"

        # 5b. Missing ISO refused
        r = subprocess.run(["bash", launcher, "--qemu", fake_qemu, "--iso", str(extracted_tar / "missing.iso"), "--dry-run"], capture_output=True, text=True)
        assert r.returncode != 0 and "iso not found" in r.stderr.lower(), f"Missing ISO not rejected: {r.stderr}"

        # 5c. Missing template disk refused
        r = subprocess.run(["bash", launcher, "--qemu", fake_qemu, "--template", str(extracted_tar / "missing.img"), "--dry-run"], capture_output=True, text=True)
        assert r.returncode != 0 and "template not found" in r.stderr.lower(), f"Missing template not rejected: {r.stderr}"

        # 5d. Samefile template overwrite refused
        r = subprocess.run(["bash", launcher, "--qemu", fake_qemu, "--work-disk", str(tmpl), "--dry-run"], capture_output=True, text=True)
        assert r.returncode != 0 and "pristine" in r.stderr.lower(), f"Template overwrite not rejected: {r.stderr}"

        # 5e. First --dry-run in path with spaces creates separate working disk
        r = subprocess.run(["bash", launcher, "--qemu", fake_qemu, "--dry-run"], capture_output=True, text=True)
        assert r.returncode == 0, f"First dry-run failed: {r.stderr}"
        work_disk = extracted_tar / "apex-os-work.img"
        assert work_disk.is_file(), "Working disk was not created"
        assert sha256_file(work_disk) == tmpl_sha_before, "Working disk differs from template on first copy"
        assert "Created writable working disk copy" in r.stdout

        # 5f. Mutate working disk; second --dry-run MUST preserve edits (never silently overwrite)
        mutated = b"USER_SAVED_WORK_SENTINEL_" + mock_disk[25:]
        work_disk.write_bytes(mutated)
        mut_sha = sha256_file(work_disk)
        r = subprocess.run(["bash", launcher, "--qemu", fake_qemu, "--dry-run"], capture_output=True, text=True)
        assert r.returncode == 0, f"Second dry-run failed: {r.stderr}"
        assert sha256_file(work_disk) == mut_sha, "Working disk was silently overwritten!"
        assert "Reusing existing working disk" in r.stdout

        # 5g. --reset-disk WITHOUT --force MUST refuse and keep mutated bytes
        r = subprocess.run(["bash", launcher, "--qemu", fake_qemu, "--reset-disk", "--dry-run"], capture_output=True, text=True)
        assert r.returncode != 0 and "--force" in r.stderr, f"--reset-disk without --force not rejected: {r.stderr}"
        assert sha256_file(work_disk) == mut_sha, "Working disk modified when --reset-disk lacked --force!"

        # 5h. --reset-disk WITH --force recreates copy from template; template untouched
        r = subprocess.run(["bash", launcher, "--qemu", fake_qemu, "--reset-disk", "--force", "--dry-run"], capture_output=True, text=True)
        assert r.returncode == 0, f"--reset-disk --force failed: {r.stderr}"
        assert sha256_file(work_disk) == tmpl_sha_before, "Working disk not restored after --reset-disk --force"
        assert sha256_file(tmpl) == tmpl_sha_before, "Pristine template was modified!"

        # 5i. --work-disk pointing at a custom subdirectory with spaces
        custom_work = tdp / "My Saved VMs" / "apex custom disk.img"
        r = subprocess.run(["bash", launcher, "--qemu", fake_qemu, "--work-disk", str(custom_work), "--diag", "--dry-run"], capture_output=True, text=True)
        assert r.returncode == 0 and custom_work.is_file(), f"Custom space-path work disk failed: {r.stderr}"
        assert "Press 'd'" in r.stdout

        # 6. Tampered file detected by checksum verification
        tamper_p = extracted_zip / "QUICKSTART.md"
        tamper_p.write_text(tamper_p.read_text(encoding="utf-8") + "tampered\n", encoding="utf-8")
        try:
            verify_checksums_file(extracted_zip / "SHA256SUMS", extracted_zip)
        except AssertionError:
            pass
        else:
            raise AssertionError("Tampered QUICKSTART.md was NOT rejected by SHA256SUMS check!")

    # 6. Fail-closed versioned payload manifest negative tests (WO 7)
    pm = load_payload_manifest(repo_root)
    good_disk = list(pm["release_disk_files"])
    good_bundle = [f.replace("{VERSION}", VERSION) for f in pm["release_bundle_files"]]
    validate_release_payload_manifest(pm, VERSION, good_disk, good_bundle, root_dirs=["APEX"])
    for label, fn in [
        ("missing_release_disk_file", lambda: validate_release_payload_manifest(pm, VERSION, good_disk[:-1], good_bundle)),
        ("undeclared_extra_disk_file", lambda: validate_release_payload_manifest(pm, VERSION, good_disk + ["UNDECL.EXE"], good_bundle)),
        ("dev_only_leak", lambda: validate_release_payload_manifest(pm, VERSION, good_disk + ["EXTM29.EXE"], good_bundle)),
        ("qual_dir_leak", lambda: validate_release_payload_manifest(pm, VERSION, good_disk, good_bundle, root_dirs=["APEX", "QUAL"])),
        ("undeclared_bundle_file", lambda: validate_release_payload_manifest(pm, VERSION, good_disk, good_bundle + ["EXTRA.TXT"])),
    ]:
        try:
            fn()
        except RuntimeError:
            pass
        else:
            raise AssertionError(f"Expected fail-closed manifest rejection for {label}")
    # 7. M51 Integrated out-of-the-box runtime mode self-test
    with tempfile.TemporaryDirectory(prefix="apex_m51_bundle_st_") as td_int:
        tdi = Path(td_int)
        out_int = tdi / "dist_int"
        mock_iso_i = b"APEX_MOCK_ISO_M51_" + os.urandom(2048)
        mock_disk_i = b"APEX_MOCK_DISK_M51_" + os.urandom(4096)
        info_i = build_bundle(
            repo_root=repo_root,
            build_dir=tdi,
            out_dir=out_int,
            require_fsck=False,
            mock_iso_bytes=mock_iso_i,
            mock_disk_bytes=mock_disk_i,
            disk_size_mib=512,
        )
        bdir_i = Path(info_i["bundle_dir"])
        assert (bdir_i / "COPYING.LGPL-2.1").is_file(), "Missing COPYING.LGPL-2.1 in integrated bundle"
        assert (bdir_i / "COPYING.LGPL-3.0").is_file(), "Missing COPYING.LGPL-3.0 in integrated bundle"
        notices_i = (bdir_i / "NOTICES.txt").read_text(encoding="utf-8")
        assert "Qt 5.15.2" in notices_i and "NOT included" not in notices_i, "Integrated NOTICES.txt mismatch"
        mf_i = json.loads((bdir_i / "MANIFEST.json").read_text(encoding="utf-8"))
        assert mf_i["integrated_runtime"]["enabled"] is True
        assert mf_i["integrated_runtime"]["disk_size_mib"] == 512
        n_inner_i = verify_checksums_file(bdir_i / "SHA256SUMS", bdir_i)
        assert n_inner_i == 14, f"Expected 14 inner checksums in integrated mode, got {n_inner_i}"
        good_bundle_i = good_bundle + ["COPYING.LGPL-2.1", "COPYING.LGPL-3.0"]
        validate_release_payload_manifest(
            pm, VERSION, good_disk + ["QT5/"], good_bundle_i, root_dirs=["APEX"], integrated_mode=True
        )
        try:
            validate_release_payload_manifest(
                pm, VERSION, good_disk + ["QT5/"], good_bundle_i, root_dirs=["APEX", "QUAL"], integrated_mode=True
            )
        except RuntimeError:
            pass
        else:
            raise AssertionError("Expected QUAL dir rejection in integrated mode")

    print("[M30_BUNDLE_SELF_TEST] PASS (18/18 minimal + M51 integrated packaging, LGPL-2.1/3.0, space-path, checksum, launcher & fail-closed manifest checks verified)")
    return 0


def main() -> int:
    ap = argparse.ArgumentParser(description=f"Build Apex OS v{VERSION} VM release bundle.")
    ap.add_argument("--repo-root", default=".", help="Path to apex-os repository root")
    ap.add_argument("--build-dir", default="build/amd64", help="Path to built AMD64 artifacts")
    ap.add_argument("--out-dir", default=f"build/amd64/release-v{VERSION}", help="Output directory for release bundle")
    ap.add_argument("--no-require-fsck", action="store_true", help="Allow skipping fsck.fat if unavailable")
    ap.add_argument("--disk-size-mib", type=int, default=16, help="Disk template size in MiB (default: 16; 512 for M51 integrated runtime)")
    ap.add_argument("--wine-dlls-dir", default=None, help="Directory with M48 Wine 10.0 PE64 DLLs to bundle into \\APEX\\QT5\\")
    ap.add_argument("--tier2-dlls-dir", default=None, help="Directory with 15 M49 MIT Tier 2 DLLs to bundle into \\APEX\\QT5\\")
    ap.add_argument("--qt-bundle-dir", default=None, help="Directory with upstream ICU-free Qt 5.15.2 + platforms/qwindows.dll + WO8QT.EXE")
    ap.add_argument("--self-test", action="store_true", help="Run offline bundle & launcher self-test")
    args = ap.parse_args()

    repo_root = Path(args.repo_root).resolve()
    if args.self_test:
        return run_self_test(repo_root)

    info = build_bundle(
        repo_root=repo_root,
        build_dir=Path(args.build_dir).resolve(),
        out_dir=Path(args.out_dir).resolve(),
        require_fsck=not args.no_require_fsck,
        disk_size_mib=args.disk_size_mib,
        wine_dlls_dir=Path(args.wine_dlls_dir).resolve() if args.wine_dlls_dir else None,
        tier2_dlls_dir=Path(args.tier2_dlls_dir).resolve() if args.tier2_dlls_dir else None,
        qt_bundle_dir=Path(args.qt_bundle_dir).resolve() if args.qt_bundle_dir else None,
    )
    print(f"[M30_BUNDLE] PASS built {BUNDLE_NAME} -> {info['out_dir'] if 'out_dir' in info else args.out_dir}")
    print(f"[M30_BUNDLE] fsck.fat template: {info['fsck_status']}")
    for name, digest in sorted(info["digests"].items()):
        print(f"  {digest}  {name}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
