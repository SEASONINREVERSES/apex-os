# Third-Party FOSS Assets, Utilities & Licenses

Apex OS bundles pre-rasterized assets and downloads pinned, **unmodified** upstream C utilities (not committed in-tree; fetched and SHA-256 verified at build/CI time) from the following Free and Open Source Software (FOSS) projects:

## 1. DejaVu Fonts (`DejaVuSans`, `DejaVuSans-Bold`, `DejaVuSansMono`)
- **Source:** DejaVu Fonts Project (`/usr/share/fonts/truetype/dejavu/`)
- **License:** Bitstream Vera Fonts License & Arev Fonts License (permissive free software license allowing redistribution and modification with copyright notice).
- **Usage:** Pre-rasterized into 8-bit anti-aliased glyph atlases (`FONTS.PAK` / `apex_fonts_data.h`) by `tools/mkfontpack.py`.

## 2. Adwaita Icon Theme
- **Source:** GNOME Adwaita Icon Theme (`/usr/share/icons/Adwaita/`)
- **License:** Dual-licensed under GNU LGPL-3.0 and Creative Commons Attribution-ShareAlike 3.0 Unported (CC BY-SA 3.0).
- **Usage:** Pre-rasterized into 32-bit ARGB desktop and application icons (`ICONS.PAK` / `apex_icons_data.h`) by `tools/mkiconpack.py`.

## 3. Vim `xxd` (`XXD.EXE`, Milestone 16+)
- **Upstream:** `vim/vim` `v9.1.1616` (commit `eeef7c77436a78cd27047b0f5fa6925d56de3cb0`), `src/xxd/xxd.c`
- **SHA-256:** `722d845d0457d22648fb0a960f81c9098d59ad8df0a437a716edb8ac1a7d5fb3`
- **License:** Vim License (GPL-compatible charityware license; unmodified upstream source).
- **Usage:** Fetched and SHA-256 verified by `tools/fetch_m16_xxd.sh` into `third_party/xxd/xxd.c`; compiled unmodified with MinGW-w64 (`\APEX\XXD.EXE`) and host `gcc` (independent reference oracle).

## 4. `zlib` / `minigzip` (`MINIGZIP.EXE`, Milestone 27+)
- **Upstream:** `madler/zlib` `v1.3.2` (tag commit `da607da`, 2026-02-17), `zlib-1.3.2.tar.gz` (`1,502,830 B`)
- **SHA-256:** `bb329a0a2cd0274d05519d61c667c062e06990d72e125ee2dfa8de64f0119d16`
- **License:** zlib License (permissive OSI-approved license; unmodified upstream source).
- **Usage:** Fetched and SHA-256 verified by `tools/fetch_m27_utils.sh` into `third_party/zlib/`; compiled unmodified with MinGW-w64 (`\APEX\MINIGZIP.EXE`) and host `gcc` (independent reference oracle).

## 5. `md4c` / `md2html` (`MD2HTML.EXE`, Milestone 27+)
- **Upstream:** `mity/md4c` `v0.6.0` (2026-09-17), `v0.6.0.tar.gz` (`268,862 B`)
- **SHA-256:** `4d151298125a81da3b2efa2e0eed8bdb7a9318569804e4fa4d7a2375ab83ef70`
- **License:** MIT License (permissive OSI-approved license; unmodified upstream source).
- **Usage:** Fetched and SHA-256 verified by `tools/fetch_m27_utils.sh` into `third_party/md4c/`; compiled unmodified with MinGW-w64 (`\APEX\MD2HTML.EXE`) and host `gcc` (independent reference oracle).

## ReactOS Null Device Driver (`third_party/imported/ros-null-drv/null.c`)

- **Upstream Project:** ReactOS (`https://github.com/reactos/reactos`)
- **Pinned Commit:** `9425bc517909906e8299c99653e2558c618a48bd`
- **Upstream Path:** `drivers/base/null/null.c` (217 lines, unmodified)
- **License:** `GPL-2.0-or-later` (SPDX `GPL-2.0+`)
- **Authors:** David Welch (1998-2018), Alex Ionescu (2007-2018)
- **SHA-256:** `56bfca7c575bfa800ad24ebea44ecb01a6823ca8543664344c5f0ebfeca17535`
- **Notice File:** `third_party/imported/ros-null-drv/NOTICE.txt`
- **Milestone:** Milestone 32 (`0.4.3`) proof port

## 7. Wine Selective DLL Reference Audit (`shlwapi.dll`, `version.dll`, Milestone 38)

- **Upstream Reference:** Wine Project / ReactOS (`https://github.com/reactos/reactos`, pinned commit `9425bc517909906e8299c99653e2558c618a48bd`, paths `dll/win32/shlwapi/` and `dll/win32/version/`).
- **Upstream License:** `LGPL-2.1-or-later`.
- **M38 Reuse Decision:** **Reference** (not imported). Upstream Wine C sources couple to `wine/debug.h`, `wine/unicode.h`, and `wineserver`/Unix-lib shims that violate Apex OS's zero-Linux-runtime-dependency gate.
- **Shipped Implementation Provenance:** **Original** (Apex OS MIT license) in `lib/apex_compat/wine_dll_m38.c`, `apps/ext_compat/shlwapi_m38.c`, and `apps/ext_compat/version_m38.c`, conforming to the published Win32/Wine ABI contracts for `shlwapi.dll` and `version.dll` with reproducible MinGW-w64 PE32+ DLL builds and zero Linux runtime dependencies.
- **Remaining `[WineSelectiveUpperLayer]` entries** in `mergedcomponents/wine_tier_manifest.inf` remain explicitly marked `status=proposed` and `provenance=proposed-upstream (Wine LGPL-2.1)` until individually audited, built, staged, and runtime-qualified.

## 8. Qt 5.15 LTS Widgets Qualification Audit (`QWINDOWS.DLL`, `APEXQT.EXE`, Milestone 39)

- **Upstream Target Evaluated:** Qt 5.15 LTS (`https://code.qt.io/cgit/qt/qtbase.git`, `LGPL-3.0-only OR GPL-2.0-only OR GPL-3.0-only`).
- **M39 Reuse Decision:** **Defer** (for upstream prebuilt LGPL-3.0 `Qt5Core.dll`/`Qt5Gui.dll`/`Qt5Widgets.dll` binary bundle). Observed dependency closure requires a >45 MiB C++17 MinGW/MSVC runtime tree (`libstdc++-6.dll`, `libgcc_s_seh-1.dll`, `libwinpthread-1.dll`) plus 400+ unimplemented COM/OLE/DirectWrite/Imm32 imports not bundled in CI.
- **Scoped M39 Qualification Deliverable (Honest Scope Change):** **Original** (Apex OS MIT license) scoped Apex-native `QWINDOWS.DLL` platform plugin + `APEXQT.EXE` Widgets qualification target (`public/include/apex_qt_m39.h`, `lib/apex_compat/qt_widgets_m39.c`, `apps/ext_compat/qwindows_m39.c`, `apps/ext_compat/apexqt_m39.c`) exercising M33 GDI/USER, M34 writable `ext2`, M35 runtime/config, and M38 `shlwapi`/`version` contracts across `M39-T01`..`T08`. Upstream `Qt5Core.dll`, `Qt5Gui.dll`, `Qt5Widgets.dll`, and `Qt5Network.dll` remain explicitly marked `status=proposed` in `mergedcomponents/wine_tier_manifest.inf`.

## 9. Microsoft exFAT Specification Reference & Patent Gate (Milestone 40)

- **Specification Source:** Microsoft exFAT File System Specification (`https://learn.microsoft.com/en-us/windows/win32/fileio/exfat-specification`, published August 2019).
- **Licensing & Patent Status:** **`OWNER_RESOLVED`** (marked resolved by project owner JW on `2026-12-12` in the shared M44 coordination document; this records a project-level owner decision and is not legal advice).
- **Distribution & Stability Status:** Apex OS sets `EXFAT_LICENSE_GATE_RESOLVED = 1U` (`public/include/apex_exfat.h`) and classifies exFAT support as **`Experimental`** until further notice (not stable). Default mounts (`ExfatMount(..., FALSE)`) permit read-write access on clean volumes, while explicit read-only mounts (`EXFAT_MOUNT_READ_ONLY` / `read_only = TRUE`) and `VolumeDirty` / `VolumeMediaFail` read-write refusals remain enforced. Historical M40–M43 entries retain their prior `0U` record verbatim.
- **Reference Policy & Provenance:** **Original** (Apex OS MIT license) in `public/include/apex_exfat.h` and `drivers/fs/exfat.c`, implemented from the published Microsoft specification. Linux's `fs/exfat/` driver (`GPL-2.0`) was **not read** and **not imported**. Independent verification in CI uses `exfatprogs` (`mkfs.exfat`, `fsck.exfat`) strictly as external host-side test tools.
