> *Historical archive note (2026-12-13 UTC, M44-10): Actual upstream Qt libraries and KDE code are not bundled in `v0.4.5` and remain deferred to `v0.5.0`. `lib/apex_compat/qt_widgets_m39.c` (frozen from expansion), `apps/ext_compat/qwindows_m39.c`, and `apps/ext_compat/apexqt_m39.c` are internal Paragon-native MIT C11 prototypes, not upstream Qt; see `docs/M44_CAPABILITY_MATRIX.md` and `docs/CREDITS.md`. This historical milestone record is preserved verbatim.*

# Milestone 39 (`0.4.10`): Qt Widgets Application & Platform Plugin Qualification

## 1. Honest Scope Report (Dependency-Evidence Decision)

Per the M39 work order: *"Choose the Qt/toolchain from observed dependency evidence. If a custom Paragon plugin becomes necessary, report it as a scope change, not equivalent proof."*

- **Observed upstream Qt 5.15 LTS dependency closure:** Prebuilt Windows `Qt5Core.dll`, `Qt5Gui.dll`, `Qt5Widgets.dll`, and `platforms/qwindows.dll` (LGPL-3.0) require a >45 MiB C++17 MinGW/MSVC runtime tree (`libstdc++-6.dll`, `libgcc_s_seh-1.dll`, `libwinpthread-1.dll`) plus 400+ COM, OLE, DirectWrite, Imm32, and Shell32 imports not bundled in the repository or Ubuntu CI runner.
- **Recorded reuse decision (`third_party/UPSTREAM_MANIFEST.json`):** **`Defer`** for the upstream prebuilt LGPL-3.0 Qt 5.15 binary bundle; `Qt5Core.dll`, `Qt5Gui.dll`, `Qt5Widgets.dll`, and `Qt5Network.dll` stay explicitly marked `status=proposed` in `mergedcomponents/wine_tier_manifest.inf`.
- **Scoped M39 deliverable (reported honestly as a scope change):** An **original** MIT C11 Paragon-native `QWINDOWS.DLL` platform plugin (`apps/ext_compat/qwindows_m39.c`) and `APEXQT.EXE` Windows GUI target (`apps/ext_compat/apexqt_m39.c`) backed by `public/include/apex_qt_m39.h` and `lib/apex_compat/qt_widgets_m39.c`. Rather than faking upstream `Qt5Widgets.dll`, this qualification harness genuinely exercises the underlying **M33 GDI/USER (`windows/core/gdi_surf.c`, `windows/core/user_wm.c`)**, **M34 writable `ext2` (`drivers/fs/ext2.c`)**, and **M38 PE32+ verification** contracts across all eight test IDs (`M39-T01`–`M39-T08`).

## 2. Underlying Contract Verification & Bug Caught During Qualification

- **USER message queue synthesis (`windows/core/user_wm.c`):** Exercising `M39-T03` + `M39-T06` exposed that `UserWmPeekMessage` synthesizes `APEX_WM_PAINT` whenever the queue is empty and a visible window has `HasDirty == TRUE`, and that `UserWmSetFocus` returns the *previous* HWND (matching Win32 `SetFocus` semantics). The event pump drains strictly while `UserWmGetQueueCount() > 0` before dispatching concurrent native GUI window input.
- **Backing-store GDI lifecycle (`M39-T04`, `M39-T07`):** Resize (`WM_SIZE`) reallocates `APEX_SURFACE` via `GdiSurfCreate` and releases the previous surface via `GdiSurfRelease`, tracked byte-for-byte with `0` leaked bytes across 32 launch/exit cycles.
- **Writable `ext2` round-trip (`M39-T05`):** Saves `/notes/m39_qt_doc.txt` through `Ext2Mkdir`/`Ext2CreateFile`/`Ext2Write`/`Ext2Sync`, unmounts, remounts, clears the editor buffer via `Edit -> Clear`, reopens via `Ext2Read`, verifies byte-for-byte equality, and runs `e2fsck -fn` when available.
