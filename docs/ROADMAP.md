# Apex OS Compatibility Roadmap

## Completed (Phases 1–16)
- Dual-arch `i386` + `amd64` kernels, Executive, HAL, FAT32/TJF, NDIS/TCP-IP, double-buffered BGA desktop, OOBE, and 13 native FOSS apps.
- Dual-arch PE/DLL loader with API-Set resolution, Ring 3 SSE/SSE2 + `FXSAVE`/`FXRSTOR`, `CP_UTF8` + `LastError`, `USER32`/`GDI32` DIB backing stores, `ADVAPI32`/`WS2_32` bridges, and `RELAY=1` return-value tracing.

## Next Engineering Milestones (In Order)
1. **CI & Repo Hygiene:** Automated GitHub Actions CI (`make host-check`, GCC + Clang dual-arch, `RELAY=1`) and out-of-tree upstream fetching (`tools/fetch_upstream_sources.sh`).
2. **First Real Wine DLL (`msvcrt.dll`):** Compile `msvcrt.dll` against Apex `kernel32.def`/`ntdll.def` import libraries and load it dynamically through `apex_ldr` in QEMU.
3. **Close Core GDI32 & WS2_32 Stubs:** Implement `CreateFontIndirectW`, `GetTextMetricsW`, `GetStockObject`, `CreateSolidBrush`, `StretchDIBits` in `gdi32`, plus `connect`, `send`, `recv`, and `getaddrinfo` in `ws2_32`.
4. **Qt 5.15 Software-Raster Milestone:** Compile and boot a real Ring 3 Qt 5.15 `"Hello World"` window (`Qt5Core`/`Qt5Gui`/`Qt5Widgets`/`qwindows.dll`) rendering onto `win32k.sys`.
5. **Media & Browser Progression:** Target a lightweight Qt5/HTML browser and audio mixer/VLC 3.0 after Qt5 Ring 3 is green; keep Firefox ESR 115 as a long-term aspirational Tier 4 target (SMP, `SRWLOCK`, full crypto/sandboxing).
