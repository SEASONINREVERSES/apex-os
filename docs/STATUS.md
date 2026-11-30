# Apex OS Component Maturity Matrix (v0.2.4)

| Component | Status | Verified Scope | Known Gaps |
|---|---|---|---|
| **AMD64 & i386 Boot / PML4 / GDT / IDT** | **Implemented & Boot-Tested (AMD64)** | Multiboot v1 boot, 4-level PML4, SSE/SSE2 + FXSAVE/FXRSTOR, PIT/PS2 IRQs | i386 boot not yet in CI; SMP on hold |
| **Per-Process Address Space & VMM64** | **Implemented (Sequential)** | `Mm64MapPageInSpace` / active CR3 page-table mapping, unified CR3 restore + `Mm64DestroyAddressSpace` cleanup on all exit paths, unaligned page-span calculation | Physical allocator is bump-only; single active Ring 3 launch context |
| **AMD64 Scheduler (`sched64.c`)** | **Cooperative Prototype** | Explicit `Ke64YieldToNextThread()` round-robin switching with 512-byte FXSAVE/FXRSTOR | Timer IRQ increments ticks only; timer-driven preemption not yet implemented |
| **AMD64 Syscalls & User Boundary** | **Hardened (Bounded Copy + SEH)** | Bounded `copy_user_cstr64`, length-bounded `SYSCALL64_WRITE_CONSOLE`, full range/alignment validation on `SYSCALL64_ALLOC_VM`, Ring 3 exception termination | Expanded Win32/NT syscall coverage still in progress |
| **PE32+ Loader & On-Demand DLLs** | **Validated Loader + Controlled Demo** | Bounds-checked headers/sections/entry-point/image range, relocation & import error propagation, on-demand `\APEX\KERNEL32.DLL` loading + IAT binding for `WIN32HEL.EXE` | Not yet tested against arbitrary unmodified external Windows binaries |
| **Deployable `KERNEL32.DLL` (PE32+)** | **Minimal Core Exports** | `GetLastError`, `SetLastError`, `GetTickCount64`, length-honoring `WriteConsoleA`, `ExitProcess` | Small subset of full Win32 Kernel32 API |
| **Win32/GDI32 Host & Kernel Subsys** | **Partial API Semantics** | Typed `GdiSelectObject` & `GdiDeleteObject` (DIB/Brush/Font/Stock), font-aware `GdiGetTextMetricsW`, `U32ShowWindow` visibility/state tracking, 32-bpp DIB/BitBlt/StretchDIBits | Kernel-linked desktop apps; not yet deployed as standalone `USER32.DLL`/`GDI32.DLL` |
| **Storage & Registry (`FAT32`, `TJF`, `CM`)** | **Implemented & Tested** | ATA PIO, FAT32 read/list, TJF WAL + USA fixups, binary `SYSTEM.HIV` mount | No AHCI/NVMe; FAT32 is read-focused |
| **Networking (`NDIS`, `TCP/IP`, `WS2_32`)** | **Partial (ARP/ICMP/UDP)** | RTL8139/e1000 framing, ARP, ICMP ping, UDP sockets | Full TCP state machine planned |
| **Qt 5.15 / Wine / VLC / Firefox** | **Planned / Out-of-Tree Staging** | `tools/stage_qt5_real.sh` downloads upstream MSYS2 Qt 5.15 DLLs; no fake stub DLLs remain | Genuine Qt5/Wine application execution not yet achieved |
