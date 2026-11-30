# Changelog

## [0.2.0] - 2026-11-29
### Added
- **Phase 14A–14E:** FOSS DejaVu font pack (`FONTS.PAK`), 14 GNOME Adwaita icons (`ICONS.PAK`), 4 procedural wallpapers, 5-tab Control Panel, interactive File Explorer, Notepad, Calculator, Regedit, Paint, Web Browser, Media Player, and Classic Games Suite (Minesweeper, Snake, Tic-Tac-Toe).
- **Phase 15A:** Dual-architecture PE32/PE32+ loader (`lib/apex_ldr`) with `HIGHLOW`/`DIR64` relocations, recursive export forwarders, Windows 10/11 API-Set redirection (`api-ms-win-*`/`ext-ms-win-*`), and DLL provenance load policy.
- **Phase 15B:** Ring 3 SSE/SSE2 enablement (`CR4.OSFXSR | CR4.OSXMMEXCPT`, `MXCSR=0x1F80`) and 512-byte `FXSAVE`/`FXRSTOR` context switching on `i386` and `amd64`; freestanding `kernel32` core with RFC 3629 `CP_UTF8`, UTF-16LE, `GetLastError`/`SetLastError`, noisy `DeviceIoControl` stubs; upgraded `host_specgen` `RELAY=1` argument, return-value, and `LastError` tracing.
- **Phase 15C–15D:** `USER32` W-API message-loop and `GDI32` 32-bpp `CreateDIBSection`/`BitBlt` software backing store (Qt 5.15 `qwindows.dll` surface); `ADVAPI32` Registry W-API -> CM and `WS2_32` WinSock 2.2 -> AFD bridges; Windows 7 SP1 (`6.1`) registry identity; 7 Stage-1 host regression tests.
- **Phase 16 & Repo Hygiene:** Expanded 13-app FOSS Suite Hub, double-buffered `800x600x32` `win32k.sys` compositor + dirty-flag desktop redraw, `amd64` worker yield fix, freestanding Clang memops, tag-pinned out-of-tree `tools/fetch_upstream_sources.sh`, GitHub Actions dual-arch CI, and root MIT `LICENSE`.

## [0.1.0] - 2026-11-28
- Initial dual-architecture (`i386` + `amd64`) NT-inspired kernel, Executive, HAL, FAT32/TJF filesystems, NDIS/RTL8139 + TCP/IP, BGA `800x600x32` desktop, OOBE, and clean-room SEH/specgen/dual-mode test framework (Phases 1–13D).
