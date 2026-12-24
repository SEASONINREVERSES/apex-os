# Paragon OS v0.5.3 Release Notes (AMD64 Developer Preview)

**Release Date:** 2026-12-24  
**Milestones:** M65–M68 (NT Fundamentals Overhaul)

## Highlights

- **M65 — Memory Manager Overhaul (`2d8b5a2`, PR #28):**
  - Replaced flat memory tracking with a per-process Virtual Address Descriptor (VAD) tree (`base/ntos/mm/amd64/mm_vad64.c`), 4-state PFN lifecycle (`FREE` / `ZEROED` / `ACTIVE` / `MODIFIED`), slab-backed Process Heap (`HeapCreate`/`HeapAlloc`/`HeapReAlloc`/`HeapFree`), and shared Section Objects (`CreateFileMappingA`/`MapViewOfFile`/`UnmapViewOfFile`) with Copy-on-Write (COW) and demand-zero page-fault resolution (`#PF` guard-stack auto-growth).
  - Added mandatory 4-byte ASCII pool tags (`ExAllocatePoolWithTag`), `mm-stats`, and `pool-tags` kernel diagnostics.

- **M66 — Executive Concurrency, Driver Primitives, Loader Hints & Kernel Modularization (`2636993`, PR #30):**
  - Implemented `ERESOURCE` reader/writer locks with lock-hierarchy enforcement (`locks`), `KeSynchronizeExecution` ISR serialization, RDTSC cycle accounting (interrupt/DPC/thread cycles), priority boost/decay, I/O Completion Ports (`CreateIoCompletionPort`/`PostQueuedCompletionStatus`/`GetQueuedCompletionStatus`), synchronous I/O cancellation (`CancelSynchronousIo`), WDM PDO→FDO device lifecycle, 1-second I/O timers, and Kernel Verifier checks (`base/ntos/ke/amd64/m66_exec.c`, `sys_m66.c`).
  - Split monolithic syscall dispatch into modular `sys_net.c`, `sys_sysmon.c`, and `sys_m66.c` units; added `exec-stats` and `m66-selftest`.

- **M67 — `win32k.sys` Scaling, Per-Thread Input Queues, GDI Batching & Shell Contracts (`ca43806`, PR #31):**
  - Added a 1,024-slot per-process Shadow GDI handle table (`windows/core/m67_win32k.c`, `sys_m67.c`) with cross-process handle isolation, zero-copy DIB sections (`CreateDIBSection`), deterministic per-process cleanup, client-side GDI batching (`GdiFlush`), GIQ integer line & top-left rect rasterizers, and pure-integer fixed-point ARGB layered compositing with an opaque fast path.
  - Implemented per-thread input queues with 16-slot key-up/button-up headroom, hung-window frosting + `SendMessageTimeout`, `AttachThreadInput`, `SPI_SETWORKAREA` clamping vs. fullscreen, 3-tier Z-order bands, `RegisterShellHookWindow` (`HSHELL_*`), `WM_DISPLAYCHANGE`/`WM_DEVICECHANGE` broadcasts, `RegNotifyChangeKeyValue`, and `LastKnownGood` ControlSet rollback.
  - Preserved all locked DLL export ordinals (append-only via `tools/gen_mingw_def.py`); added `win32k-stats` and `m67-selftest`.

- **M68 — Ring 3 Shell Decoupling (`WINLOGON.EXE` + `PRGNDESK.EXE`), Lucovsky SEH & Out-of-Process Crash Capture (`444a572`, PR #32):**
  - Added Ring 3 session supervisor `WINLOGON.EXE` (`apps/winlogon/winlogon.c`) enforcing crash-only respawn (clean exits `0` and `STATUS_CONTROL_C_EXIT` stop without respawn; abnormal crashes respawn up to 2× with deterministic GDI/window teardown; ≥3 crashes fall back to `\APEX\CMD.EXE`) and swappable `Shell=` values with `LastKnownGood` rollback.
  - Added decoupled Ring 3 desktop shell `PRGNDESK.EXE` (`apps/desktop/paragondesk.c`) consuming M67 `USER32`/`SHELL32` contracts (`SPI_SETWORKAREA`, `SHAppBarMessage`, `RegisterShellHookWindow`, `SetLayeredWindowAttributes`) and signaling boot health (`SYSCALL64_M68_MARK_BOOT_OK`).
  - Implemented Lucovsky 1st/2nd-chance SEH dispatch (all three filter codes + nested `try/finally` `AbnormalTermination()`), Ring 0 out-of-process crash capture resilient to trashed user `RSP`, 128 KiB direct-to-extent `'MDMP'` minidump headers with hardware watchdog disabled, NMI all-CPU dump telemetry, `winlogon-stats`, and `m68-selftest`.

## Verification
- **28/28 CI checks green** across host ASan/UBSan suites (including the M68 WinSE deterministic 500-cycle concurrent stress/soak verifying zero GDI/DIB/window leaks), dual-chipset live QEMU (`pc` BGA + `q35` virtio-gpu 2D), Wine/Qt/Debug/Storage/UEFI/Network/Apps gates, and `verify_m43_release_audit.py --expected-version 0.5.3`.
- Kernel ELF (`apex_krnl64.elf`): `756 KiB` (`< 8 MiB` bound), strict W^X, zero Ring 0 FP/SSE instructions, zero `KeUserModeCallback` calls.
