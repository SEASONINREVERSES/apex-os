# M51 Design & Contract: Out-of-the-Box Integrated Runtime & `512 MiB` Disk Expansion

**Status:** Active (`m51-integrated-runtime`, based on `main` `40dd44ea8f2e604d154f05cd6964d067e45f5cee`, `VERSION=0.5.0` held)  
**Target Release:** `v0.5.1`

## 1. Objective

Transition Paragon OS from a minimal `16 MiB` base disk template (where upstream Wine `10.0`, M49 Tier 2 DLLs, and Qt `5.15.2` were staged only during CI qualification) to an **out-of-the-box integrated `512 MiB` FAT32 runtime disk image** that ships all qualified upstream components directly in the release bundle with full `GPL-3.0`, `LGPL-3.0`, and `LGPL-2.1` compliance.

## 2. Disk Geometry & Out-of-the-Box Layout

- **Disk Size:** `512 MiB` (`1,048,576` sectors, MBR partition 1 type `0x0C` FAT32 starting at LBA `2048`), formatted deterministically via `mkfs.fat -F 32 --invariant` with `SOURCE_DATE_EPOCH` and verified cleanly by `fsck.fat -n`.
- **Headroom:** `512 MiB` provides `> 450 MiB` of free space after the integrated runtime so upcoming `v0.5.1` apps (Paragon File Explorer, Paragon Task Manager, debugging suite, browser code/binaries, and user-tested Windows NT PE64 binaries) fit without re-engineering disk geometry.
- **Directory Layout:**
  - `\APEX\` — Preserves all core Paragon OS runtime files verbatim (`NATIVE.EXE`, `SYSTEM.HIV`, `CMD.EXE`, `GUIAPP.EXE`, `KERNEL32.DLL`, `MSVCRT.DLL`, `USER32.DLL`, `GDI32.DLL`, `FONTS.PAK`, `ICONS.PAK`, `EXTM28.EXE`, `XXD.EXE`, `MINIGZIP.EXE`, `MD2HTML.EXE`, `M27DOC.MD`, `README.TXT`). All `331` locked `v0.4.5` core DLL ordinals remain unchanged.
  - `\APEX\QT5\` — Integrated out-of-the-box PE64 Qt `5.15.2` + Wine `10.0` + Tier 2 runtime directory:
    - Upstream ICU-free Qt `5.15.2` (`Qt5Core.dll`, `Qt5Gui.dll`, `Qt5Widgets.dll`, `platforms\qwindows.dll`) + pinned MinGW-w64 runtime DLLs (`libgcc_s_seh-1.dll`, `libstdc++-6.dll`, `libwinpthread-1.dll`)
    - Reproducibly built offline upstream Wine `10.0` (`SHLWAPI.DLL`, `VERSION.DLL`)
    - All `15` reproducible MIT Tier 2 DLLs (`102` exports)
    - Launchable Qt `5.15.2` GUI binary (`WO8QT.EXE`) ready to execute directly from the shipped disk image without any external staging.

## 3. Licensing & Corresponding-Source Compliance

- **MIT License (`LICENSE`):** Original Paragon OS code and the `15` M49 Tier 2 DLLs.
- **GNU GRUB `2.14` (`GPL-3.0-or-later`):** `COPYING.GPL-3.0` + `grub-2.14.tar.xz` / `.sig`.
- **ReactOS `null.c` (`GPL-2.0-or-later`):** `COPYING.GPL-2.0` + `ros-null-drv-NOTICE.txt` + repository corresponding source.
- **Upstream Wine `10.0` (`LGPL-2.1-or-later`):** `COPYING.LGPL-2.1` + `m48-wine-10.0-corresponding-source.tar.gz`.
- **Upstream Qt `5.15.2` (`LGPL-3.0-only`):** `COPYING.LGPL-3.0` + `NOTICES.txt` relinking notice + `qtbase-everywhere-src-5.15.2.tar.xz` shipped alongside `v0.5.1` release assets.
- **MinGW-w64 GCC `8.1.0` Runtime DLLs (`GPL-3.0-with-GCC-exception` / `MIT` winpthreads):** Tracked in `THIRD_PARTY_LICENSES.md`, `third_party/UPSTREAM_MANIFEST.json`, and `NOTICES.txt`.

## 4. Acceptance & CI Qualification Criteria (`M51-T01` – `M51-T05`)

1. **`M51-T01` (Reuse & License Audit):** `verify_m31_reuse_controls.py` PASS with `COPYING.LGPL-3.0`, updated `THIRD_PARTY_LICENSES.md`, and `UPSTREAM_MANIFEST.json`.
2. **`M51-T02` (Deterministic `512 MiB` Integrated Bundle):** `tools/build_release_bundle.py` with `--wine-dlls-dir`, `--tier2-dlls-dir`, and `--qt-bundle-dir` produces a `512 MiB` `fsck.fat -n`-clean disk template whose `\APEX\` files pass `verify_dll_contracts.py` and whose bundle includes `COPYING.LGPL-2.1`, `COPYING.LGPL-3.0`, and updated `NOTICES.txt`.
3. **`M51-T03` (Out-of-the-Box BGA `800x600x32` Live Qt Boot):** Boot the **unmodified** integrated release ISO + `512 MiB` disk template in QEMU (zero `\QUAL\` staging), run `run-pe \APEX\QT5\WO8QT.EXE`, verify blue→green Space transition (`63,456` px), Escape `rc=0`, `0` kernel leaks, and same-boot `gui-release` desktop recovery.
4. **`M51-T04` (Out-of-the-Box Pure `virtio-gpu` 2D Live Qt Boot):** Same unmodified integrated image under `-vga none -device virtio-gpu-pci`, verifying live Qt rendering, input, `0` leaks, and same-boot `gui-release` recovery.
5. **`M51-T05` (Zero Regression):** All existing `ci.yml`, `M47`, `M48`, `M49`, and `build_release_bundle.py --self-test` checks pass green.
