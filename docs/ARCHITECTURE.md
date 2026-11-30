# Apex OS Architecture Overview

## Kernel & Executive
- **Dual-Architecture:** 32-bit x86 (`0x80000000` higher-half) and 64-bit Long Mode (`0xFFFFFFFF80000000` higher-half + `0xFFFF800000000000` direct physical map).
- **Ring 3 SSE/SSE2 & FPU:** `CR4.OSFXSR | CR4.OSXMMEXCPT`, default Windows ABI `MXCSR=0x1F80`, and 16-byte-aligned 512-byte `FXSAVE`/`FXRSTOR` per-thread context switching.
- **Portable SEH:** `APEX_TRY` / `APEX_EXCEPT` / `APEX_FINALLY` with `ProbeForRead` / `ProbeForWrite` and hardware `#PF`/`#GP`/`#DE`/`#UD` trap dispatch.
- **Compositor (`win32k.sys`):** Double-buffered `800x600x32` off-screen backbuffer with dirty-flag redraw in `shell/desktop.c`.

## Win32 & Selective Compatibility Layer
- **Loader (`lib/apex_ldr`):** Dual-arch PE32/PE32+ relocations (`HIGHLOW`, `DIR64`), recursive export forwarders, Windows 10/11 API-Set redirection (`api-ms-win-*` / `ext-ms-win-*`), and DLL provenance load policy.
- **Apex-Native Core DLLs:** `ntdll.dll`, `kernelbase.dll`, `kernel32.dll` (RFC 3629 `CP_UTF8` + UTF-16LE + noisy `DeviceIoControl` stubs), `user32.dll` (W-API message loop), `gdi32.dll` (32-bpp `CreateDIBSection` + `BitBlt` backing store), `advapi32.dll` (Registry W-API -> CM), and `ws2_32.dll` (WinSock 2.2 -> AFD TCP/IP).
- **Selective Upper-Layer DLLs (Out-of-Tree):** LGPL-2.1 Wine userland DLLs (`msvcrt`, `ucrtbase`, `comctl32`, `comdlg32`, `shell32`, `shlwapi`, `ole32`, `oleaut32`, `winmm`, `imm32`, `dwmapi`, `uxtheme`, `version`, `crypt32`, `bcrypt`) and Qt 5.15 LTS software-raster (`qwindows.dll`).
