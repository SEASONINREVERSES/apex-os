# Apex OS Component Maturity Matrix

This matrix separates **implemented and verified code** from **partial foundations, test fixtures, and planned milestones**.

| Component | Status | Honest Technical Reality |
|---|---|---|
| Dual-Arch Boot & HAL (`i386` + `amd64`) | **Implemented** | Multiboot v1 -> 32-bit higher-half / 64-bit 4-level PML4 Long Mode, GDT/TSS, IDT, PIC/PIT, COM1 serial, Ring 3 SSE/SSE2 (`CR4.OSFXSR\|OSXMMEXCPT`, `MXCSR=0x1F80`) + `FXSAVE`/`FXRSTOR`. |
| Hardened `amd64` Syscall Boundary | **Implemented** | Centralized `copy_user_cstr64` + `ProbeForRead`/`ProbeForWrite` under `APEX_TRY`/`APEX_EXCEPT`, NUL-safe `SYSCALL64_READ_FILE_TEXT`, Ring 3 exception containment (terminates faulting process without halting kernel), per-process CR3 activation in `Ps64RunNativePeImage`. |
| Ring 3 Demo PE32+ Executables | **Implemented** | `NATIVE.EXE`, `CMD.EXE`, and `GUIAPP.EXE` compile as standalone PE32+ images and execute in Ring 3 via `SYSCALL`. |
| Desktop & 13 Built-In FOSS Apps | **Implemented (Kernel-Linked)** | Double-buffered BGA `800x600x32` compositor (`win32k.sys`), DejaVu fonts, Adwaita icons, OOBE, and 13 built-in apps currently link into the kernel ELF rather than running as isolated user processes. |
| PE/DLL Loader & API-Set (`lib/apex_ldr`) | **Partial** | Parses PE32/PE32+, relocations, forwarders, and `api-ms-win-*` redirects; verified via host tests. End-to-end loading of an independently compiled external Windows PE importing real DLLs is the next milestone. |
| Core Win32 `.spec` & Libraries (`kernel32`/`user32`/`gdi32`/`advapi32`/`ws2_32`) | **Partial** | Core `CP_UTF8`, `LastError`, `USER32` message loop, `GDI32` 32-bpp DIB/BitBlt, `ADVAPI32` RegW, and `WS2_32` socket bookkeeping are implemented and host-tested; `.def`/stub objects are not yet linked into standalone deployable PE DLLs. |
| Networking (`net/ndis`, `net/tcpip`) | **Partial** | RTL8139 DMA, checksums, ARP, ICMP ping, and AFD socket table bookkeeping are implemented. Full TCP state machine (handshake, sequencing, retransmission, stream send/recv) is **Planned**. |
| Qt 5.15 Software-Raster GDI32/USER32 Surface | **Implemented (Core API)** | Removed fake `mkqt5pack.py` placeholders; `gdi32.spec` now has 0 stubs (`StretchDIBits`, `CreateSolidBrush`, `GetStockObject`, `SetBkMode`, `SetTextColor`, `CreateFontIndirectW`, `GetTextMetricsW` all implemented) and `tools/stage_qt5_real.sh` stages genuine upstream Qt 5.15 DLLs. |
| Upstream Wine / Qt 5.15 / VLC / Firefox | **Planned** | Fetched out-of-tree via `tools/fetch_upstream_sources.sh` into git-ignored `third_party/`. None are compiled or running on Apex yet. |
