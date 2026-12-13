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

## 10. GNU GRUB 2.14 BIOS Bootloader (`i386-pc`, Milestone 44-04)

- **Upstream Project:** GNU GRUB (`https://www.gnu.org/software/grub/`, download archive `https://ftp.gnu.org/gnu/grub`)
- **Version:** `2.14` (built **unmodified** from official upstream release tarball by `tools/build_grub_stages.py`; zero upstream source patches)
- **License:** `GPL-3.0-or-later` (full unmodified license text shipped at repository root `COPYING.GPL-3.0`, `35,147` bytes, SHA-256 `8ceb4b9ee5adedde47b31e975c1d90c73ad27b6b165a1dcd80c7c545eb65b903`, byte-identical to `grub-2.14/COPYING`)
- **Source Tarball:** `grub-2.14.tar.xz` (`https://ftp.gnu.org/gnu/grub/grub-2.14.tar.xz`), `7,725,668` bytes, SHA-256 `bc8d3c73535b8838d8c8e2654d73edc4e6ae8c8acdb45d5df5dc9a1547446d43`
- **Detached OpenPGP Signature:** `grub-2.14.tar.xz.sig` (`https://ftp.gnu.org/gnu/grub/grub-2.14.tar.xz.sig`), `566` bytes, SHA-256 `f933ac49593f3459f6b99fcdd54d2fd05d7dd0e3fe5828c0151e801b92b7404a`
- **Pinned Minimal Public Key (`tools/grub/grub-release-key.asc`):** SHA-256 `0896264ea737b1021a83e28b86c06cb9d354669fb1e42e4bde6ffdb3b0af175c`; RSA-4096 tag-6 primary public-key packet (`525` bytes, SHA-256 `4983dabf5c4802ebcd9b6e81e8627564bb6902fba0bfe5e932a3a143948e4b56`) cross-checked byte-identical across `https://ftp.gnu.org/gnu/gnu-keyring.gpg` (keyring SHA-256 `4ca09b53f83528ed6b73d2e212f03f659fedc7e16da6369f0ae7b6da5c0acf82`), `keys.openpgp.org`, `keyserver.ubuntu.com`, and Arch Linux GRUB `PKGBUILD` `validpgpkeys`.
- **Signature Verification Proof (`tools/verify_grub_gpg.py`):** Direct primary-key signature (`signing_mode: "direct_primary_key"`, `VALIDSIG` field 1 == field 10 == `BE5C23209ACDDACEB20DB0A28C8189F1988C2166`, key ID `8C8189F1988C2166`, UID `Daniel Kiper <dkiper@net-space.pl>`, `SIG_ID BgQxdA4DmCi8Gm92K+lMRVKFs6o`, `2026-01-14T19:02:33Z`, `pk_algo=1`, `hash_algo=10`, `sig_class=00`). Primary key capabilities `scESC` (expires `2029-04-24T20:27:15Z`); sole subkey `1BE37633B1B7EA3E057CC384955D1898DC24BB87` (`955D1898DC24BB87`) is encryption-only (`e`, expires `2029-04-24T20:26:58Z`, `18x` `!` binding signature); `revocations: []`.
- **Usage & Boundary:** Provides the standalone BIOS `i386-pc` boot chain — `grub_boot.bin` (`440` B MBR bootstrap), `grub_core.img` (`333,824` B = `652` contiguous post-MBR gap sectors, `LBA 1..652`, embedded prefix `(,msdos2)/boot/grub`, compiled from `14` requested / `34` transitive modules plus embedded rescue config and `memdisk` tar holding `early_installed.cfg`), and `grub-mkrescue` ISO staging. GRUB runs strictly prior to Multiboot v1 handoff to `apex_krnl64.elf` and is not linked into the kernel binary.
- **Corresponding Source Obligation (`GPL-3.0-or-later` §6(d)):** Any distributed `v0.4.5+` release archive or bootable image embedding GNU GRUB 2.14 binaries must include `COPYING.GPL-3.0` and host unmodified `grub-2.14.tar.xz` and `grub-2.14.tar.xz.sig` alongside the binaries on the same network server (e.g., as GitHub Release assets) with equivalent access terms. Separate historical backfill for the `v0.4.1` ISO is tracked as an owner release-management item and is not modified by this branch.
