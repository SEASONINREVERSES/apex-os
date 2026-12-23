# Paragon OS M45 Work Order 8: Windows x64/MinGW-w64 PE Qt Qualification Contract

**Scope:** M45 Chunk 4 (WO 8 only) — Genuine Windows x64/MinGW-w64 PE32+ Qt execution qualification, Windows reference baseline, machine-verified dependency/ABI gap audit, and strict `\QUAL\` boundary enforcement.

## 1. Pre-Declared Minimum Pass Criteria (All Five Required)

A Windows x64/MinGW-w64 PE Qt fixture (`WO8QT.EXE`, built from `tools/m45_wo8/wo8_qt_ref.cpp` against pinned upstream Qt 5 Widgets) passes WO 8 end-to-end on a target OS **only** when all five criteria succeed on the exact same pinned binary bytes:

1. **Platform plugin loads:** Upstream `platforms/qwindows.dll` loads inside the process (verified via live module list / `QT_DEBUG_PLUGINS=1` and `QGuiApplication::platformName() == "windows"`).
2. **Window renders:** A visible top-level `QWidget` (`360x220`, `"Paragon WO8 Qt Reference"`) paints its initial idle color (`#1E50A0`, blue) to the window surface.
3. **Real input produces an expected visible state change:** Live window input (button click or `Space` key press) transitions the widget to `STATE=ACTIVE`, visibly repainting the window to green (`#1E963C`) with non-zero pixel delta.
4. **Clean close:** Live window close (`WM_CLOSE` or `Escape`) exits cleanly with exit code `0`.
5. **Desktop remains usable:** On Paragon OS, the BGA `800x600x32` desktop remains responsive after execution or failure with zero kernel pool/PFN/handle leaks.

## 2. Four-Stage Failure Attribution Taxonomy

Every qualification run classifies execution outcomes into one of four explicit stages (never collapsing loader/plugin/rendering/input failures into a generic error):

- **`loader`**: PE32+ image or static/dynamic DLL dependency loading fails (e.g., missing DLL, unresolved import, pool limit, 8.3/LFN path constraint, `\QUAL\` search-path restriction, `.pdata`/TLS/relocation rejection).
- **`plugin`**: Process reaches `QApplication` initialization, but Qt fails to discover or load `platforms/qwindows.dll`.
- **`rendering`**: `qwindows.dll` loads, but window creation or visible painting fails to produce the expected initial frame.
- **`input`**: Initial window renders, but real input fails to trigger the expected visible state transition or clean window close.

## 3. Display Baseline, Claim Discipline & Staging Boundaries

- **Display baseline:** Existing BGA `800x600x32` remains the required qualification baseline. Native `libqapex` and any bounded `virtio-gpu` 2D work remain separate and cannot delay or substitute for the PE Qt gate.
- **Claim discipline:** Results are scoped strictly to the pinned fixture (`WO8QT.EXE`), pinned upstream Qt build, and exercised features — never generalized as "Qt compatible."
- **Strict `\QUAL\` staging boundary:** Qualification fixtures stage strictly under `\QUAL\` on a **disposable copy** of the immutable RC disk template (`\APEX\` remains **100% untouched**, verified by full pre/post inventory SHA-256 hash diffs). If strict `\QUAL\` staging or current loader/filesystem limits cannot support the upstream Qt DLL/plugin layout, execution stops cleanly at that boundary and reports the exact machine-verified blockers for owner review rather than silently modifying `\APEX\` or adding mock Qt shims.
- **Regression gates:** WO 6 (lifecycle, fault containment, same-boot post-fault desktop), WO 7 (digest-pinned two-build repeatability), M30 (4-boot exact-media qualification), and the locked ABI remain mandatory regression gates. Frozen `v0.4.5`, `refs/tags/v0.4.5`, and `VERSION` (`0.4.5`) remain untouched.

## 4. Recorded Scoped WO 8 Results (`M45` Run `49541592242`, `38534d6` → `main` `104667f`)

- **Qualification run:** [M45 WO 8 Run `49541592242`](https://github.com/SEASONINREVERSES/paragon-os/actions/runs/49541592242) (`m45-wo8-qt-qual.yml`, `38534d6`, merged tree-identically to `main` at `104667f`).
- **Windows x64/MinGW-w64 reference (Job 1):** **PASSED** all 5 pre-declared criteria on pinned upstream Qt `5.15.19` (`WO8QT.EXE` + `platforms/qwindows.dll` verified via `EnumProcessModules` and `QGuiApplication::platformName() == "windows"`, visible `#1E50A0` → `#1E963C` input transition, clean exit `0`).
- **Paragon OS live probe & closure audit (Job 2):** **Stopped cleanly at `loader` before entry** under strict disposable `\QUAL\` staging (`\APEX\` untouched, full inventory hash diffs clean). Machine-verified blockers: `28` closure files (`71,287,308 B` total), `6` DLLs exceeding the `2 MiB` kernel pool (`POOL64_SIZE`), `20/28` non-8.3 filenames requiring FAT32 LFN, `542` missing Win32/Wine imports, `28` `.pdata` unwind tables, `10` TLS directories, and `27` `DllMain` entry points.
- **Closure & status:** **Option 2 closed the M45 WO 8 assessment** (honest failure attribution at `loader` with zero mock shims and zero `\APEX\` modifications). **Upstream Qt and upstream Wine remain unqualified** and deferred to `v0.5.0` (`M47`–`M49`, with M48 Stop/Go and final Qt-gate authority held by the project maintainer).
