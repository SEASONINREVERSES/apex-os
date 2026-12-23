> *Historical archive note (2026-12-13 UTC, M44-10): Actual upstream Qt libraries and KDE code are not bundled in `v0.4.5` and remain deferred to `v0.5.0`. `lib/apex_compat/qt_widgets_m39.c` (frozen from expansion), `apps/ext_compat/qwindows_m39.c`, and `apps/ext_compat/apexqt_m39.c` are internal Paragon-native MIT C11 prototypes, not upstream Qt; see `docs/M44_CAPABILITY_MATRIX.md` and `docs/CREDITS.md`. This historical milestone record is preserved verbatim.*

# Milestone 39 (`0.4.10`) Qualification Report

## 1. Commit & CI Status

- **Target milestone:** M39 (`0.4.10`, Nightly + Fast Gate; `VERSION` held at `0.4.1`).
- **Previous verified CI baseline:** M38 (`15dea85`, Run #106, `39` passed / `2` skipped / `0` failed, `4m 28s` job / `4m 32s` total, `[HOST_M38TEST] 57/57`, `[VERIFY_QEMU_M38] PASS`).
- **Offline verification:** `host_m39test` ASan+UBSan `176/176` PASS (`0` leaked surfaces, windows, timers, or pool bytes), `-Wstack-usage=4096 -Werror` kernel stack check PASS, `make host-check` PASS, `make ARCH=amd64` + `RELAY=1` + `ARCH=i386` PASS, `verify_m31_reuse_controls.py` `8/8` PASS, `verify_qemu_log.sh --m39-self-test` `6/6` PASS (`238/238` total / `229/229` auto).
- **Live CI status:** Pending push (will also build `QWINDOWS.DLL` and `APEXQT.EXE` via `x86_64-w64-mingw32-gcc`, run `host_m39test_asan --check-pe`, run `e2fsck -fn` on the Qt-written `ext2` image, and verify `[M39_QT_PASS]` in QEMU).

## 2. Test Matrix (`M39-T01`–`M39-T08`)

| Test ID | Description | Offline Status | Live CI Status |
| :--- | :--- | :--- | :--- |
| `M39-T01` | Reproducible MIT build of `QWINDOWS.DLL` + `APEXQT.EXE` (scoped Paragon-native QPA harness; upstream Qt 5.15 deferred) | PASS (descriptor); SKIPPED offline (no `mingw-w64` in sandbox) | Pending push (`--check-pe`) |
| `M39-T02` | Initializes through recorded `qwindows.dll` platform plugin (`ABI v1`) | PASS | Pending push |
| `M39-T03` | Menus (`File`/`Edit`), modal dialogs, text input/backspace, scrolling, timers, Tab/Esc/Arrow keyboard navigation | PASS | Pending push |
| `M39-T04` | Font measurement (`8x16` metrics) & GDI backing-store painting coherent across resize & expose | PASS | Pending push |
| `M39-T05` | Open/save `/notes/m39_qt_doc.txt` on writable `ext2` + unmount/remount + `e2fsck -fn` | PASS | Pending push |
| `M39-T06` | Concurrent native GUI window stays interactive (`HitTest`, `SetFocus`, `PostMessage`) | PASS | Pending push |
| `M39-T07` | 32 repeated launch/exit cycles leave `0` leaked surfaces, windows, timers, or bytes | PASS | Pending push |
| `M39-T08` | Missing plugin, ABI mismatch, or missing QtWidgets dep produces controlled diagnostic failure | PASS | Pending push |

## 3. Reuse & Provenance Decisions

- **`qt-widgets-target` (upstream Qt 5.15 LTS LGPL-3.0):** Decision = **`Defer`** (recorded in `third_party/UPSTREAM_MANIFEST.json` and `THIRD_PARTY_LICENSES.md`).
- **Scoped M39 implementation:** **`original`** (Paragon OS MIT) — honestly reported as a scope change exercising the real M33 GDI/USER and M34 `ext2` subsystems, not equivalent proof of running upstream `Qt5Widgets.dll`.

## 4. Known Limitations & Open Items

- Upstream prebuilt LGPL-3.0 `Qt5Core.dll`/`Qt5Gui.dll`/`Qt5Widgets.dll`/`Qt5Network.dll` remain `status=proposed` in `mergedcomponents/wine_tier_manifest.inf` until C++17 runtime + COM/OLE/DirectWrite/Imm32 closures are implemented.
- Verifier self-test count advances from `232/232` (`223/223` auto) to **`238/238` (`229/229` auto)**.
