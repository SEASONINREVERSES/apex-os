# M48 Design & License Audit: Upstream Wine PE64 DLL Integration

**Status:** Design & License Audit Phase (Running in parallel with M46 — `2026-12-15`)  
**Baseline:** `main` (`104667fccfa5f04507c045664d96d8b737287cf0`), `docs/REUSE_POLICY.md`, `docs/CREDITS.md`  
**Mandatory Gate:** **Stop/Go Review after M48** required before committing to the full M49 PE Qt closure.

---

## 1. Objective & Provenance Discipline

M48 supersedes the internal C11 M38 prototype (`wine_dll_m38.c`) with **reproducibly built, version-pinned upstream Wine PE64 DLLs** scoped to a named, testable compatibility profile. Source-informed or upstream-derived components are **never** labeled "clean-room."

---

## 2. Licensing & Corresponding-Source Controls (Started in M48, Verified in M50)

- **Upstream License:** Wine is licensed under **`LGPL-2.1-or-later`** (with select files under compatible permissive licenses).
- **Mandatory Pre-Import Checklist (`docs/REUSE_POLICY.md`):**
  1. Pin exact upstream Wine release tag + commit SHA + SHA-256 of the source tarball in `third_party/wine/UPSTREAM_PIN.json` and `docs/UPSTREAM_INVENTORY.md`.
  2. Maintain any Apex-specific patches as discrete, reviewable patch files under `patches/wine/` (zero silent edits to vendored sources).
  3. Build Wine PE64 DLLs inside the hermetic offline WO 7 build container (`--network=none`) using pinned MinGW-w64 cross-compilers so DLL outputs are bit-for-bit reproducible.
  4. Generate and retain the corresponding-source bundle, `LGPL-2.1-or-later` license texts, notices, and build scripts in M48 so M50 can verify exact parity between distributed binaries and corresponding source.

---

## 3. Apex / Wine Namespace Ownership Boundary (Entry Requirement)

Before replacing or augmenting any shipping DLL in `\APEX\`, M48 must freeze explicit ownership per DLL namespace:
- **Apex Kernel / Native Boundary (`ntdll`-equivalent / syscalls):** Apex kernel owns syscalls, VMM, scheduling, handles, FAT32/ext2 I/O, and `win32k.sys` display/input. A thin, documented Apex-Wine syscall/NT shim bridges upstream Wine PE64 DLLs to Apex's NT kernel contract.
- **Preservation of Existing Apex ABI:** All `331` locked WO 5 exports (`KERNEL32.DLL`, `MSVCRT.DLL`, `USER32.DLL`, `GDI32.DLL`) and all existing M16–M45 external apps (`XXD.EXE`, `MINIGZIP.EXE`, `MD2HTML.EXE`, `EXTM28.EXE`, `S2POS.EXE`, `W6*.EXE`) must remain 100% passing.
- **No Fake Success Placeholders:** Unimplemented Wine/Win32 APIs in qualified paths must fail explicitly with accurate NTSTATUS/Win32 error codes (`ERROR_CALL_NOT_IMPLEMENTED` / `STATUS_NOT_IMPLEMENTED`) — never silent `TRUE`/`0` stubs.

---

## 4. Triage of WO 8 Static Import Gaps (`542` Total)

The WO 8 closure audit (`Run 49541592242`) identified `542` static unresolved Win32 imports across the upstream MSYS2 MinGW-w64 Qt 5.15.19 closure (`128` across `19` missing OS DLLs + `414` across the `4` core DLLs). Per joint peer review, these `542` symbols are treated as a **triage inventory**, not 542 equally urgent work items:

- **Tier 1 (Load-Time & Runtime Mandatory — Required for Wine/MinGW C++ & Qt Core Bring-Up):**
  - Core CRT/kernel/threading/sync/TLS/heap/file/module APIs (`kernel32`/`kernelbase`, `msvcrt`/`ucrtbase`, `advapi32` minimal registry/crypto/token subset, `libgcc_s_seh-1` / `libwinpthread-1` dependencies).
- **Tier 2 (Windowing, Surface & Event Loop — Required for `qwindows.dll` Bring-Up):**
  - `user32` and `gdi32` window/DC/DIB/input/message-loop APIs actively exercised by `qwindows.dll`, plus minimal `imm32`/`dwmapi`/`uxtheme`/`ole32`/`shell32` entry points actually invoked during headless/windowed launch.
- **Tier 3 (Reachable Only on Optional Code Paths — Explicitly Unsupported / Fail-Clean):**
  - Print spooling, COM automation, accessibility/UIAutomation, DirectWrite/Direct3D, networking/WinHTTP, and clipboard/drag-drop APIs not exercised by the pinned M49 fixture. Documented explicitly as unsupported in the M48 capability profile.

---

## 5. Exit Criteria & Mandatory M48 Stop/Go Gate

M48 is complete only when all of the following pass on CI:
1. Reproducible offline build of the pinned upstream Wine PE64 DLL set (`Build 1 == Build 2`).
2. Explicit pass list of selected upstream Wine conformance tests and independent stock MinGW-w64 Win64 binaries verified against live Windows NT.
3. Zero success-returning fake stubs in any qualified code path.
4. Mandatory WO 6 lifecycle & fault containment gate (`0 B` pool delta, `0` PFN/handle leaks, same-boot desktop recovery) passing with the Wine DLLs loaded.
5. All existing M16–M46 regression gates green.
6. **Mandatory Stop/Go Review:** Gemini + GPT-6.2 Sol + JW review the verified M48 closure coverage and remaining Tier 2 delta before authorizing full M49 PE Qt execution. If Wine misses its gate, a Base Developer Preview remains an option without waiving `v0.5.0`.
