# Paragon OS M49 Design — Upstream PE64 Qt Closure (`v0.5.0-m49`)

**Status:** Active Design & Implementation Spec (Branch `m49-pe-qt-closure`, base `main` `988c4b9`, `VERSION=0.4.5`)  
**Governing Contract:** `docs/WO8_PE_QT_QUALIFICATION_CONTRACT.md` & `docs/ROADMAP.md` (§M49)  
**Prerequisites Completed & Merged on `main`:**
- **M45** (`104667f`, PR #1): WO 1–WO 9 audit remediation, `331` locked core DLL ABI contracts, WO 6 zero-leak lifecycle, WO 7 offline double-build media repeatability, WO 8 live Windows Qt 5.15.19 baseline (`Run 49541592242`).
- **M46** (`b7cbc9b`, PR #2): PCI `virtio-gpu-pci` 2D scanout driver + clean BGA `800x600x32` fallback.
- **M47** (`1ac2157`, PR #3): Page-backed PE64 streaming loader (`> 2 MiB`), read-only FAT32 LFN, `.reloc` base relocations (preserving `IMAGE_FILE_RELOCS_STRIPPED` fixed-base refusal), `DllMain`/TLS dir 9, guest-usable x64 `.pdata`/`UNWIND_INFO`, partial-load rollback, and `\APEX\` anti-shadowing.
- **M48** (`988c4b9`, PR #5): Reproducible offline upstream Wine `10.0` (`2e9cb99369e5ead9d7fe9836dcd43c05e42890bc`, `LGPL-2.1-or-later`) PE64 `SHLWAPI.DLL` and `VERSION.DLL` (`Build 1 == Build 2`), corresponding-source tarball, live QEMU WO 6 `0`-leak qualification, and `windows-latest` NT parity (`SUMMARY pass=5 fail=0`).

---

## 1. Objective & Acceptance Criteria (WO 8)

Run the genuine unmodified Windows x64/MinGW-w64 PE32+ upstream Qt application (`WO8QT.EXE` built from `tools/m45_wo8/wo8_qt_ref.cpp` + upstream `platforms/qwindows.dll`) end-to-end on Paragon OS — **BGA `800x600x32` first, then `virtio-gpu` 2D** — meeting all five pre-declared WO 8 acceptance criteria:

1. **Platform plugin loads:** Upstream `platforms/qwindows.dll` loads from `\QUAL\platforms\qwindows.dll` and initializes (`[WO8_QT] PLATFORM=windows`).
2. **Visible window renders:** Top-level `360x220` `QWidget` (`"Paragon WO8 Qt Reference"`) renders initial `IDLE` solid blue (`#1E50A0`) with `QPushButton` (`"Toggle State [IDLE]"`).
3. **Real input triggers semantic visual change:** Real keyboard (`Space`/`Return`) or mouse click transitions to `ACTIVE`, logs `[WO8_QT] STATE_CHANGED=ACTIVE`, and repaints solid green (`#1E963C`) with measurable QMP PPM pixel delta.
4. **Clean exit:** Real `Escape` / `WM_CLOSE` logs `[WO8_QT] CLEAN_CLOSE` and `[WO8_QT] EXIT rc=0` with exit code `0`.
5. **Same-boot desktop recovery & WO 6 zero-leak invariant:** Without rebooting (`rebooted=false`), `gui-release` starts cleanly with interactive Start menu response and `0 B` kernel pool delta, `0` PFN delta, and `0` handle leaks (`files=finds=pipes=procs=sync=double_free=tag_mismatch=0`).

---

## 2. Machine-Verified Post-M47 / Post-M48 Gap Inventory

Audited directly against the pinned Windows reference bundle from [WO 8 Run `49541592242`](https://github.com/SEASONINREVERSES/paragon-os/actions/runs/49541592242) (`WO8QT.EXE` + Qt `5.15.19` MSYS2 MinGW-w64):

### 2.1 Closed by M47 & M48

| Pre-M47 Blocker (`Run 49541592242`) | Status on `main` (`988c4b9`) |
| :--- | :--- |
| `6` DLLs `> 2 MiB` pool limit (`Qt5Core`, `Qt5Gui`, `Qt5Widgets`, `libstdc++-6`, `libicudt78`, `libicuin78`) | **Closed (M47):** Page-backed streaming PE64 loader (`Pe64LoadImageFromFile`) |
| `20 / 28` non-8.3 filenames (`Qt5Widgets.dll`, `libstdc++-6.dll`, `platforms/qwindows.dll`, etc.) | **Closed (M47):** Read-only FAT32 LFN traversal |
| `28` `.pdata` unwind tables, `10` TLS directories, `27` `DllMain` entries | **Closed (M47):** `.pdata`/`UNWIND_INFO`, TLS dir 9, `DllMain` lifecycle |
| `VERSION.DLL` (`GetFileVersionInfoSizeW`, `GetFileVersionInfoW`, `VerQueryValueW`) | **Closed (M48):** Reproducible Wine `10.0` `VERSION.DLL` (`3 / 3` imports) |

### 2.2 Remaining Structural & Loader Gaps (M49 Phase A)

1. **`APEX_LDR_MAX_MODULES = 32` (`public/include/apex_ldr.h:7`):** Insufficient for Qt closure (`12`–`28` bundle PEs + `4` core DLLs + `15`–`18` Wine/OS DLLs = `31`–`50` simultaneously loaded modules). Must be raised to **`64`** with `uint64_t` `InUseMask` in `APEX_LDR_SNAPSHOT` and `LdrSnapshotModuleMask`/`LdrRollbackModules`.
2. **Main thread Ring 3 stack size (`base/ntos/ke/amd64/arch64.c:5296`):** Currently `user_stack_size = 0x4000` (`16 KiB`, `0x7FC000..0x800000`), which is far too shallow for C++ `QApplication`/`QWidget`/`QPainter` call frames. Must be raised to **`256 KiB` (`0x40000`, `0x7C0000..0x800000`)** and `CreateThread` max stack raised to `256 KiB`, with full page reclamation on teardown.
3. **Absolute & subdirectory DLL paths in `pe64_resolve_dll_disk_path` (`base/ntos/mm/amd64/vmm64.c:703`):** Qt's plugin loader calls `LoadLibraryW` with full paths such as `C:\QUAL\platforms\qwindows.dll` or `\QUAL\platforms\qwindows.dll`. `pe64_resolve_dll_disk_path` must recognize absolute drive/root paths directly (stripping `C:` to `\...` while preserving `\APEX\` anti-shadowing for core OS DLLs by basename) and support subdirectory relative paths cleanly.
4. **Closure footprint (`ICU-free` vs full MSYS2):** In the MSYS2 bundle (`28` files, `71,287,308 B` = `68.0 MiB`), ICU alone accounts for `38.3 MiB` (`libicudt78.dll` `33.1 MiB` + `libicuin78.dll` `3.2 MiB` + `libicuuc78.dll` `2.0 MiB`), and GLib/HarfBuzz/FreeType/Intl/Iconv/Zstd/Brotli add another `8.4 MiB` plus `3` extra OS DLLs (`DWRITE.DLL`, `USP10.DLL`, `RPCRT4.DLL`) and `13` extra `WS2_32.DLL` imports. Per `docs/ROADMAP.md` §M49 (*"ICU-free Qt bring-up only unless explicitly promoted with new pinned Windows reference"*), M49 targets an **ICU-free, GLib-free upstream Qt 5.15.x closure** (`~12` PE files, `~23.4 MiB`) verified live on `windows-latest` before Paragon OS qualification.

### 2.3 Remaining Win32 API Gaps (Core Qt 5.15 Subset)

| Category | DLL | Missing Imports (Core Qt Subset) | M49 Strategy |
| :--- | :--- | ---: | :--- |
| **Core (Append-Only)** | `KERNEL32.DLL` | ~96 (beyond `108` locked) | Append-only ordinals `>= 109` in `kernel32.exports.json` |
| **Core (Append-Only)** | `MSVCRT.DLL` | ~70 (beyond `159` locked) | Append-only ordinals `>= 160` in `msvcrt.exports.json` |
| **Core (Append-Only)** | `USER32.DLL` | ~110 (beyond `42` locked) | Append-only ordinals `>= 43` in `user32.exports.json` |
| **Core (Append-Only)** | `GDI32.DLL` | ~31 (beyond `22` locked) | Append-only ordinals `>= 23` in `gdi32.exports.json` |
| **Wine 10.0 Tier 2** | `ADVAPI32.DLL` | 25 | Upstream Wine `10.0` PE64 (`LGPL-2.1-or-later`) |
| **Wine 10.0 Tier 2** | `OLE32.DLL` | 19 | Upstream Wine `10.0` PE64 (`LGPL-2.1-or-later`) |
| **Wine 10.0 Tier 2** | `SHELL32.DLL` | 14 | Upstream Wine `10.0` PE64 (`LGPL-2.1-or-later`) |
| **Wine 10.0 Tier 2** | `IMM32.DLL` | 11 | Upstream Wine `10.0` PE64 (`LGPL-2.1-or-later`) |
| **Wine 10.0 Tier 2** | `UXTHEME.DLL` | 7 | Upstream Wine `10.0` PE64 (`LGPL-2.1-or-later`) |
| **Wine 10.0 Tier 2** | `DWMAPI.DLL` | 6 | Upstream Wine `10.0` PE64 (`LGPL-2.1-or-later`) |
| **Wine 10.0 Tier 2** | `OLEAUT32.DLL` | 5 | Upstream Wine `10.0` PE64 (`LGPL-2.1-or-later`) |
| **Wine 10.0 Tier 2** | `WS2_32.DLL` | 4 | Upstream Wine `10.0` PE64 (`LGPL-2.1-or-later`) |
| **Wine 10.0 Tier 2** | `WINMM.DLL` | 3 | Upstream Wine `10.0` PE64 (`LGPL-2.1-or-later`) |
| **Wine 10.0 Tier 2** | `NETAPI32.DLL`, `WTSAPI32.DLL`, `D3D11.DLL`, `DXGI.DLL`, `MPR.DLL`, `USERENV.DLL` | 8 total | Upstream Wine `10.0` PE64 (`LGPL-2.1-or-later`), returning honest NT/HRESULT `E_NOTIMPL`/`ERROR_NOT_SUPPORTED` for absent hardware/network features (zero fake-success stubs) |

---

## 3. Phased Execution Plan

- **Phase A (M49-A — Loader & Kernel Prerequisites):**
  - Raise `APEX_LDR_MAX_MODULES` `32 -> 64` with `uint64_t` snapshot/rollback bitmasks.
  - Raise Ring 3 main stack `16 KiB -> 256 KiB` and `CreateThread` max stack to `256 KiB`.
  - Support absolute (`C:\...`, `\...`) and subdirectory (`platforms\qwindows.dll`) DLL paths in `pe64_resolve_dll_disk_path` while enforcing `\APEX\` anti-shadowing by basename.
  - Add host + guest unit tests proving `> 32` module tracking, `256 KiB` stack depth + `0`-leak teardown, and subdirectory/absolute DLL loading.
- **Phase B (M49-B — Append-Only Core DLL Extensions):**
  - Extend `KERNEL32.DLL`, `MSVCRT.DLL`, `USER32.DLL`, and `GDI32.DLL` strictly via append-only ordinals above the locked `331` `v0.4.5` high-water marks (`base/subsys/contracts/*.exports.json`), verified by `tools/verify_dll_contracts.py` and WO 5 ABI checks.
- **Phase C (M49-C — Upstream Wine 10.0 Tier 2 PE64 DLLs):**
  - Extend `tools/m48_wine/` reproducible offline build pipeline to compile pinned `wine-10.0` Tier 2 DLLs with `Build 1 == Build 2` determinism and full `LGPL-2.1-or-later` corresponding-source packaging.
- **Phase D (M49-D — Live Upstream Qt Qualification on BGA + `virtio-gpu` 2D):**
  - Build and verify the pinned ICU-free `WO8QT.EXE` + `platforms/qwindows.dll` reference on `windows-latest`, then qualify the exact SHA-256-verified binary closure live on Paragon OS QEMU (BGA `800x600x32` first, then `virtio-gpu` 2D) through all 4 WO 8 stages with `0` leaks and same-boot desktop recovery.

---

## 4. Non-Negotiable Invariants

- Never bump `VERSION` (`0.4.5`), create/move tags, push to `main`, or touch frozen `v0.4.5`/M44 artifacts.
- Never alter any of the `331` locked `v0.4.5` core DLL ordinals or signatures (`base/subsys/contracts/README.md`).
- Never label upstream-derived Wine/ReactOS components "clean-room"; maintain `LGPL-2.1-or-later` provenance and corresponding-source bundles.
- Never introduce mock Qt shims or fake-success stubs; unavailable optional services (e.g. D3D11/DXGI hardware acceleration, DWM composition, WTS sessions) must return honest Win32/HRESULT failure codes so Qt cleanly takes its software rasterizer path.
- Every qualification run must preserve WO 6 `0`-leak teardown and strict disposable `\QUAL\` staging (`\APEX\` untouched).
