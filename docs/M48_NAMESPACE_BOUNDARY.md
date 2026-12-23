# M48 Frozen Paragon / Wine Namespace Ownership Boundary & WO 8 Triage

**Status:** Frozen Entry Requirement (`M48`, `2026-12-17`)  
**Upstream Pin:** `wine-10.0` (`2e9cb99369e5ead9d7fe9836dcd43c05e42890bc`, `LGPL-2.1-or-later`)  
**Provenance Discipline:** All DLLs compiled from `third_party/imported/wine-10.0/` are labeled **upstream-derived (`LGPL-2.1-or-later`)** and are never described as clean-room.

## 1. DLL Namespace Ownership Matrix

| DLL / Layer | Owner | Staging Path | License | Boundary Rule |
| :--- | :--- | :--- | :--- | :--- |
| Kernel / Syscalls / VMM / FAT32 / `win32k.sys` | **Paragon OS Native** | `apex_krnl64.elf` | MIT (+ `ros-null-drv` GPL-2.0+) | Exclusive owner of Ring 0, handles, memory, display, input |
| `KERNEL32.DLL` (`108` exports, `0x180000000`) | **Paragon OS Native (Locked WO 5 ABI)** | `\APEX\KERNEL32.DLL` | MIT | Never shadowed or replaced; fixed-base `RELOCS_STRIPPED` |
| `MSVCRT.DLL` (`159` exports, `0x184000000`) | **Paragon OS Native (Locked WO 5 ABI)** | `\APEX\MSVCRT.DLL` | MIT | Never shadowed or replaced; fixed-base `RELOCS_STRIPPED` |
| `USER32.DLL` (`42` exports, `0x188000000`) | **Paragon OS Native (Locked WO 5 ABI)** | `\APEX\USER32.DLL` | MIT | Never shadowed or replaced; fixed-base `RELOCS_STRIPPED` |
| `GDI32.DLL` (`22` exports, `0x18A000000`) | **Paragon OS Native (Locked WO 5 ABI)** | `\APEX\GDI32.DLL` | MIT | Never shadowed or replaced; fixed-base `RELOCS_STRIPPED` |
| `SHLWAPI.DLL` (PE32+ relocatable, `.reloc` + `.pdata`) | **Upstream Wine 10.0 + Paragon Thin Shim** | `\QUAL\SHLWAPI.DLL` (M48 qual) | `LGPL-2.1-or-later` | Compiled unmodified from `wine-10.0/dlls/kernelbase/{path,string}.c` |
| `VERSION.DLL` (PE32+ relocatable, `.reloc` + `.pdata`) | **Upstream Wine 10.0 + Paragon Thin Shim** | `\QUAL\VERSION.DLL` (M48 qual) | `LGPL-2.1-or-later` | Compiled unmodified from `wine-10.0/dlls/kernelbase/version.c` |

## 2. Thin Paragon-Wine NT Shim Contract (`tools/m48_wine/shim/`)

Upstream Wine 10.0 `dlls/kernelbase/{path,string,version}.c` invoke a narrow, auditable set of NT/RTL helpers. The MIT-licensed Paragon-Wine shim bridges only those exact helpers directly onto Paragon's locked `KERNEL32.DLL` + `MSVCRT.DLL`:

- **Memory / String Conversion:** `RtlCreateUnicodeStringFromAsciiz`, `RtlFreeUnicodeString`, `RtlUnicodeToMultiByteN`, `RtlUnicodeToMultiByteSize`, `RtlDowncaseUnicodeChar`, `RtlMoveMemory` → `HeapAlloc`/`HeapFree`/`MultiByteToWideChar`/`WideCharToMultiByte`/`memmove`.
- **PE Header / Resource Lookup:** `RtlImageNtHeader`, `LdrFindResource_U` → pure in-memory PE32+ header & `.rsrc` directory tree traversal (zero kernel syscalls required).
- **OS Version Bridge:** `RtlGetVersion` → delegates to Paragon `KERNEL32.DLL!GetVersionExA`.
- **Honest Fail-Clean Unimplemented Paths (Zero Fake Success Stubs):**
  - `RtlQueryInformationActivationContext` → returns `STATUS_SXS_KEY_NOT_FOUND` (standard NT status when no SxS activation context is active).
  - `RtlGetProductInfo` → returns `FALSE` with `SetLastError(ERROR_CALL_NOT_IMPLEMENTED)`.
  - Unimplemented `VERSION.DLL` installer APIs (`VerFindFileA/W`, `VerInstallFileA/W`) and unimplemented `SHLWAPI.DLL` registry/shell-COM APIs → explicitly call `SetLastError(ERROR_CALL_NOT_IMPLEMENTED)` and return failure (`0` / `FALSE` / `E_NOTIMPL`). Never return silent `TRUE` or `0` success.

## 3. Triage of WO 8 Static Import Gaps (`542` Total)

From WO 8 (`Run 49541592242`), the `542` static unresolved imports across the upstream MSYS2 MinGW-w64 Qt `5.15.19` closure (`128` across `19` missing OS DLLs + `414` across the `4` core DLLs) are triaged into three explicit tiers:

- **Tier 1 (Load-Time & Runtime Mandatory — M48 Foundation & M49 Core Gate):**
  - `SHLWAPI.DLL` & `VERSION.DLL`: **Addressed in M48** via reproducibly built upstream Wine 10.0 PE64 DLLs (superseding the M38 internal C11 prototypes).
  - Remaining Tier 1 delta for M48 Stop/Go review: core `KERNEL32`/`MSVCRT`/`ADVAPI32`/`WS2_32` symbols required by `libgcc_s_seh-1.dll`, `libwinpthread-1.dll`, `libstdc++-6.dll`, and `Qt5Core.dll`.
- **Tier 2 (Windowing, Surface & Event Loop — M49 `qwindows.dll` Gate):**
  - `USER32`/`GDI32` window/DC/DIB/input APIs plus minimal `IMM32`/`DWMAPI`/`UXTHEME`/`OLE32`/`SHELL32` entry points actively exercised during `WO8QT.EXE` launch and repaint.
- **Tier 3 (Optional Code Paths — Explicitly Unsupported / Fail-Clean):**
  - Print spooling (`WINSPOOL`), COM automation (`OLEAUT32`), UIAutomation/Accessibility, DirectWrite/Direct3D, WinHTTP, and clipboard/drag-drop APIs not exercised by `WO8QT.EXE`. Must fail cleanly with `ERROR_CALL_NOT_IMPLEMENTED` / `E_NOTIMPL`.
