# Third-Party FOSS Assets, Utilities & Licenses

Paragon OS bundles pre-rasterized assets and downloads pinned, **unmodified** upstream C utilities (not committed in-tree; fetched and SHA-256 verified at build/CI time) from the following Free and Open Source Software (FOSS) projects:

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

## 6. ReactOS Null Device Driver (`third_party/imported/ros-null-drv/null.c`)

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
- **M38 Reuse Decision:** **Reference** (not imported). Upstream Wine C sources couple to `wine/debug.h`, `wine/unicode.h`, and `wineserver`/Unix-lib shims that violate Paragon OS's zero-Linux-runtime-dependency gate.
- **Internal Prototype Provenance (Not Upstream Wine):** **Original / source-informed** internal Paragon-native MIT C11 prototype (`lib/apex_compat/wine_dll_m38.c`, `apps/ext_compat/shlwapi_m38.c`, and `apps/ext_compat/version_m38.c`; not labeled clean-room where upstream sources were consulted). Actual upstream Wine DLL binaries are **absent** and deferred to `v0.5.0`.
- **Remaining `[WineSelectiveUpperLayer]` entries** in `mergedcomponents/wine_tier_manifest.inf` remain explicitly marked `status=proposed` and `provenance=proposed-upstream (Wine LGPL-2.1)` until individually audited, built, staged, and runtime-qualified.

## 8. Qt 5.15 LTS Widgets Qualification Audit (`QWINDOWS.DLL`, `APEXQT.EXE`, Milestone 39)

- **Upstream Target Evaluated:** Qt 5.15 LTS (`https://code.qt.io/cgit/qt/qtbase.git`, `LGPL-3.0-only OR GPL-2.0-only OR GPL-3.0-only`).
- **M39 Reuse Decision:** **Defer** (for upstream prebuilt LGPL-3.0 `Qt5Core.dll`/`Qt5Gui.dll`/`Qt5Widgets.dll` binary bundle). Observed dependency closure requires a >45 MiB C++17 MinGW/MSVC runtime tree (`libstdc++-6.dll`, `libgcc_s_seh-1.dll`, `libwinpthread-1.dll`) plus 400+ unimplemented COM/OLE/DirectWrite/Imm32 imports not bundled in CI.
- **Internal Prototype Status (Not Upstream Qt — Deferred to `v0.5.0`):** `public/include/apex_qt_m39.h`, `lib/apex_compat/qt_widgets_m39.c` (**frozen from expansion** per M44 owner directive §23), `apps/ext_compat/qwindows_m39.c`, and `apps/ext_compat/apexqt_m39.c` are internal Paragon-native MIT C11 prototypes exercising M33 GDI/USER, M34 writable `ext2`, M35 runtime/config, and M38 contracts (`M39-T01`..`T08`). **Actual upstream Qt libraries and KDE code are NOT bundled in `v0.4.5`.** Exact upstream Qt license texts (e.g., LGPL-3.0 / GPL-2.0 / GPL-3.0), notices, build provenance, and dynamic-linking/corresponding-source materials will be added when a specific Qt release, module set, third-party dependency closure, and linking model are selected for `v0.5.0` (see `docs/CREDITS.md` and `docs/M44_CAPABILITY_MATRIX.md`). Upstream `Qt5Core.dll`, `Qt5Gui.dll`, `Qt5Widgets.dll`, and `Qt5Network.dll` remain `status=proposed` in `mergedcomponents/wine_tier_manifest.inf`.

## 9. Microsoft exFAT Specification Reference (Milestone 40 — Shelved / Removed)

- **Status (`2026-12-13` UTC / `2026-12-12` PST):** **Shelved indefinitely and removed** from the active repository per owner decision, in favor of integrating `ext3` at an undetermined future date. All active exFAT source, header, and test files (`drivers/fs/exfat.c`, `drivers/fs/m40_selftest.c`, `public/include/apex_exfat.h`, `tools/host_m40test.c`) have been removed, `exfat-spec-reference` has been moved out of `candidates` to `shelved_components` in `third_party/UPSTREAM_MANIFEST.json`, and `exfatprogs` is no longer used in CI.
- **Active Filesystems:** **FAT32** (runtime/user partition) and **ext2** (root/boot partition).
- **Historical Note:** Prior M40 implementation was original Paragon OS MIT C11 written from the published August 2019 Microsoft exFAT specification (Linux `fs/exfat/` `GPL-2.0` was never read or imported). Historical milestone records are preserved verbatim with archive banners.

## 10. GNU GRUB 2.14 BIOS Bootloader (`i386-pc`, Milestone 44-04)

- **Upstream Project:** GNU GRUB (`https://www.gnu.org/software/grub/`, download archive `https://ftp.gnu.org/gnu/grub`)
- **Version:** `2.14` (fetched by `tools/fetch_m44_grub.sh`, signature-verified by `tools/verify_m44_gpg.py`, built **unmodified** from official upstream release tarball by `tools/build_m44_grub_stages.sh`, and transplant-tested by `tools/verify_m44_grub_transplant.py`; zero upstream source patches)
- **License:** `GPL-3.0-or-later` (full unmodified license text shipped at repository root `COPYING.GPL-3.0`, `35,147` bytes, SHA-256 `8ceb4b9ee5adedde47b31e975c1d90c73ad27b6b165a1dcd80c7c545eb65b903`, byte-identical to `grub-2.14/COPYING`)
- **Source Tarball:** `grub-2.14.tar.xz` (`https://ftp.gnu.org/gnu/grub/grub-2.14.tar.xz`), `7,725,668` bytes, SHA-256 `bc8d3c73535b8838d8c8e2654d73edc4e6ae8c8acdb45d5df5dc9a1547446d43`
- **Detached OpenPGP Signature:** `grub-2.14.tar.xz.sig` (`https://ftp.gnu.org/gnu/grub/grub-2.14.tar.xz.sig`), `566` bytes, SHA-256 `f933ac49593f3459f6b99fcdd54d2fd05d7dd0e3fe5828c0151e801b92b7404a`
- **Pinned Minimal Public Key (`tools/grub/grub-release-key.asc`):** SHA-256 `0896264ea737b1021a83e28b86c06cb9d354669fb1e42e4bde6ffdb3b0af175c`; RSA-4096 tag-6 primary public-key packet (`525` bytes, SHA-256 `4983dabf5c4802ebcd9b6e81e8627564bb6902fba0bfe5e932a3a143948e4b56`) cross-checked byte-identical across `https://ftp.gnu.org/gnu/gnu-keyring.gpg` (keyring SHA-256 `4ca09b53f83528ed6b73d2e212f03f659fedc7e16da6369f0ae7b6da5c0acf82`), `keys.openpgp.org`, `keyserver.ubuntu.com`, and Arch Linux GRUB `PKGBUILD` `validpgpkeys`.
- **Signature Verification Proof (`tools/verify_m44_gpg.py`):** Direct primary-key signature (`signing_mode: "direct_primary_key"`, `VALIDSIG` field 1 == field 10 == `BE5C23209ACDDACEB20DB0A28C8189F1988C2166`, key ID `8C8189F1988C2166`, UID `Daniel Kiper <dkiper@net-space.pl>`, `SIG_ID BgQxdA4DmCi8Gm92K+lMRVKFs6o`, `2026-01-14T19:02:33Z`, `pk_algo=1`, `hash_algo=10`, `sig_class=00`). Primary key capabilities `scESC` (expires `2029-04-24T20:27:15Z`); sole subkey `1BE37633B1B7EA3E057CC384955D1898DC24BB87` (`955D1898DC24BB87`) is encryption-only (`e`, expires `2029-04-24T20:26:58Z`, `18x` `!` binding signature); `revocations: []`.
- **Usage & Boundary:** Provides the standalone BIOS `i386-pc` boot chain — `grub_boot.bin` (`440` B MBR bootstrap), `grub_core.img` (`333,824` B = `652` contiguous post-MBR gap sectors, `LBA 1..652`, embedded prefix `(,msdos2)/boot/grub`, compiled from `14` requested / `34` transitive modules plus embedded rescue config and `memdisk` tar holding `early_installed.cfg`), and `grub-mkrescue` ISO staging. GRUB runs strictly prior to Multiboot v1 handoff to `apex_krnl64.elf` and is not linked into the kernel binary.
- **Corresponding Source Obligation (`GPL-3.0-or-later` §6(d)):** Any distributed `v0.4.5+` release archive or bootable image embedding GNU GRUB 2.14 binaries must include `COPYING.GPL-3.0` and host unmodified `grub-2.14.tar.xz` and `grub-2.14.tar.xz.sig` alongside the binaries on the same network server (e.g., as GitHub Release assets) with equivalent access terms. Separate historical backfill for the `v0.4.1` ISO is tracked as an owner release-management item and is not modified by this branch.

## 11. Upstream Wine 10.0 Selective Ring 3 PE64 DLLs (`SHLWAPI.DLL`, `VERSION.DLL`, Milestone 48)

- **Upstream Project:** The Wine Project (`https://www.winehq.org/`, Git mirror `https://github.com/wine-mirror/wine`)
- **Pinned Version:** `wine-10.0` (commit `2e9cb99369e5ead9d7fe9836dcd43c05e42890bc`)
- **Source Tarball:** `wine-10.0.tar.xz` (`https://dl.winehq.org/wine/source/10.0/wine-10.0.tar.xz`), SHA-256 `c5e0b3f5f7efafb30e9cd4d9c624b85c583171d33549d933cd3402f341ac3601`
- **License:** `LGPL-2.1-or-later` (full unmodified license text shipped at repository root `COPYING.LGPL-2.1`, SHA-256 `e237fa56668030e928551ddd60f05df5fe957f75eab874bbd017e085ed722e7c`, byte-identical to `wine-10.0/COPYING.LIB`)
- **Provenance & Boundary:** Unmodified upstream source files are vendored under `third_party/imported/wine-10.0/` and hash-verified against `third_party/wine/UPSTREAM_PIN.json` on every CI run (`tools/m48_wine/verify_wine_pin.py`). Any discrete patches live under `patches/wine/`, and MIT-licensed Paragon NT/Debug shim glue lives under `tools/m48_wine/shim/`. Built reproducibly offline in the WO 7 container (`--network=none`) as separate Ring 3 PE32+ DLLs (`SHLWAPI.DLL`, `VERSION.DLL`) never linked into the kernel binary. Source-derived Wine components are never labeled clean-room.
- **Corresponding Source Obligation (`LGPL-2.1-or-later`):** Distributed builds ship `COPYING.LGPL-2.1`, `THIRD_PARTY_LICENSES.md`, `third_party/wine/UPSTREAM_PIN.json`, the corresponding-source bundle (pinned upstream sources, `patches/wine/`, shim, and build script), and preserve dynamic DLL relinking.

## 12. M49 Tier 2 PE64 DLLs & Qualification-Only Upstream Qt 5.15.2 (Milestone 49)

- **Paragon Tier 2 PE64 OS DLLs (`tools/m49_qt/tier2/`, 15 DLLs, `102` exports):** Original MIT-licensed Paragon OS C11 implementations (`ADVAPI32`, `OLE32`, `SHELL32`, `IMM32`, `UXTHEME`, `DWMAPI`, `OLEAUT32`, `WS2_32`, `WINMM`, `NETAPI32`, `WTSAPI32`, `D3D11`, `DXGI`, `MPR`, `USERENV`) built deterministically offline (`Build 1 == Build 2`) by `tools/m49_qt/build_tier2_dlls.py` with genuine `.reloc` and `.pdata` directories and zero fake-success stubs.
- **Qualification-Only Upstream Qt 5.15.2 (`win64_mingw81`, ICU-free):** Official upstream Qt Project `5.15.2` Windows x64 MinGW `8.1.0` binaries (`Qt5Core.dll`, `Qt5Gui.dll`, `Qt5Widgets.dll`, `platforms/qwindows.dll`, plus MinGW runtime `libgcc_s_seh-1.dll`, `libstdc++-6.dll`, `libwinpthread-1.dll`; upstream license `LGPL-3.0-only OR GPL-2.0-only OR GPL-3.0-only`) are fetched **strictly during CI qualification** (`m49-pe-qt-qual.yml` and `release-candidate.yml` `m49-qt-windows-ref`) to build and verify `WO8QT.EXE` on both native Windows NT and Paragon OS QEMU (`\QUAL\` disposable staging; `\APEX\` untouched).
- **Base Release Bundle Boundary:** **Upstream Qt `5.15.2` binaries are NOT vendored in this repository and are NOT shipped inside the base Paragon OS release archive/ISO/disk template.** Consequently, the base `v0.5.0` release bundle incurs no `LGPL-3.0` Qt binary redistribution obligation; if a future distribution ever bundles upstream Qt binaries, full `LGPL-3.0` license texts, notices, dynamic relinking preservation, and corresponding source will be required.

## 13. M51 Integrated Out-of-the-Box Upstream Runtime (`Qt 5.15.2`, `MinGW-w64 8.1.0`, `Wine 10.0`, `15` MIT Tier 2 DLLs)

- **Distribution Policy (`v0.5.1+`):** Starting with Milestone 51 (`v0.5.1`), integrated release disk templates (`512 MiB` MBR+FAT32, `--disk-size-mib 512`) bundle all qualified upstream user-mode runtime components out of the box under `\APEX\QT5\` (leaving core `\APEX\*` byte-for-byte intact):
  - **Upstream ICU-Free Qt `5.15.2` (`win64_mingw81`):** `Qt5Core.dll`, `Qt5Gui.dll`, `Qt5Widgets.dll`, `platforms/qwindows.dll`, and launchable Qt verification app `WO8QT.EXE`.
    - **Upstream Project:** The Qt Project (`https://code.qt.io/cgit/qt/qtbase.git`, official binary archive via `aqtinstall` `5.15.2` `win64_mingw81`)
    - **License:** `LGPL-3.0-only OR GPL-2.0-only OR GPL-3.0-only` (full unmodified GNU LGPL v3.0 text shipped at repository root `COPYING.LGPL-3.0`, `7,652` bytes, SHA-256 `e3a994d82e644b03a792a930f574002658412f62407f5fee083f2555c5f23118`, alongside `COPYING.GPL-3.0`).
    - **Dynamic Relinking & Corresponding Source (`LGPL-3.0-only` §4):** Qt libraries are shipped as separate dynamically linked Ring 3 PE32+ DLLs in `\APEX\QT5\` (never statically linked into the kernel or executables), preserving end-user ability to replace or relink Qt DLLs. Distributed integrated releases accompany binaries with `COPYING.LGPL-3.0`, `COPYING.GPL-3.0`, `THIRD_PARTY_LICENSES.md`, `NOTICES.txt`, and corresponding-source access.
  - **MinGW-w64 `8.1.0` Runtime DLLs:** `libgcc_s_seh-1.dll`, `libstdc++-6.dll`, `libwinpthread-1.dll` (`GPL-3.0-or-later WITH GCC-exception-3.1` and MIT/BSD winpthreads; full `COPYING.GPL-3.0` included).
  - **Upstream Wine `10.0` PE64 DLLs:** `SHLWAPI.DLL`, `VERSION.DLL` (`LGPL-2.1-or-later`, full `COPYING.LGPL-2.1` included; see §11).
  - **Paragon Tier 2 PE64 DLLs (`15` DLLs, `102` exports):** Original MIT-licensed Paragon OS C11 DLLs (see §12).
