# Apex OS Roadmap (`v0.3.0` – `v0.4.0` Interactive Application Platform)

This roadmap records verified milestones through **Milestone 25 (`v0.3.2-m25`)** and tracks the active development phase (**M23–M29**, targeting **`v0.3.0`–`v0.4.0`**) to turn individually verified demonstrations into a dependable interactive application platform.

> **Target Goal by `v0.4.0`:** Boot AMD64, launch an external Ring 3 application from the desktop, interact with multiple windows, process data through child utilities, save the result, and reopen it after reboot—with independent CI verification.

*(All future milestone versions through `v0.4.0` are proposed acceptance targets, not claims of implementation.)*

## Architecture Strategy

- **Primary target:** **AMD64 (`x86_64`)** is the default build architecture (`ARCH ?= amd64`) and the primary target for all new features, external Win32/CRT/GUI compatibility work, and release acceptance.
- **Frozen i386 baseline:** **i386 (`x86-32`)** is frozen at tag **`i386-freeze-v0.2.38c`** (branch `i386-frozen`, commit `42b154e`, [CI Run #69](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47526285424/job/145693444952)). No new features or AMD64 parity are promised; `main` may diverge. Temporary i386 smoke checks remain active on `main` until the **M28** reassessment checkpoint (`docs/CI_POLICY.md`).
- **32-bit apps on AMD64 (WOW64):** Separate architectural program; remains **deferred / undecided**.
- **i386 fix policy:** Only verified security fixes, upstream toolchain reproduction fixes, and baseline documentation corrections are accepted on `i386-frozen`.

## Completed & Verified Milestones (`M1–M25`)

| Milestone | Scope | Verification |
| :--- | :--- | :--- |
| **M1–M11** (`v0.2.0`–`v0.2.26`) | Dual-arch bootstrap, PE/DLL loader (`lib/apex_ldr/ldr.c`), strict W^X & `EFER.NXE`, rollback & PT reclamation, dependency cycles, adversarial sweeps, ASan+UBSan + `-m32` fuzzers, `isa-debug-exit` CI harness, first external MinGW-w64 `EXTHELLO.EXE` | Verified green in CI |
| **M12** (`v0.2.27`) | Dynamic `VirtualAlloc`/`VirtualFree`/`VirtualProtect`, Process Heap, runtime `LoadLibraryA`/`GetProcAddress`/`FreeLibrary` (`EXTM12.EXE`) | Verified green in CI |
| **M13** (`v0.2.28`) | Read-only FAT32 file input & `MSVCRT.DLL` CRT-linked target (`EXTCKSUM.EXE`, `CRC32=0xF1DB3B08`) | Verified green in CI |
| **M14** (`v0.2.29`, flake fix `v0.2.38b`) | Uniprocessor `200 Hz` PIT Ring 3 preemption (`FXSAVE`/`FXRSTOR`, per-thread `TEB64` `GS_BASE`), IRQL spinlocks (`PREEMPT64`) | Verified green in CI ([Run #68](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47524857618/job/145689021432), [Run #69](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47526285424/job/145693444952)) |
| **M15** (`v0.2.30`, fallbacks `v0.2.32`) | i386 3-level PAE paging & hardware NX enforcement (`pentium3,+nx`, `pentium3` fallback, `pentium` no-PAE halt) | Verified green in CI ([Run #69](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47526285424/job/145693444952)) |
| **M16** (`v0.2.31`–`v0.2.32`) | Unmodified third-party `vim/src/xxd/xxd.c` (`v9.1.1616`, `XXD.EXE`) with strict byte-for-byte output oracle | Verified green in CI ([Run #69](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47526285424/job/145693444952), Runs #71–#72, #75) |
| **M17** (`v0.2.33`–`v0.2.34`) | Preemptive heap & coordinated dynamic-loader concurrency (`EXTM17.EXE`, `LOADING`/`UNLOADING` rules) | Verified green in CI ([Run #69](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47526285424/job/145693444952), Runs #71–#72, #75) |
| **M18** (`v0.2.35`–`v0.2.35h`) | Writable FAT32 `\APEX\<8.3>` files, FSInfo sync, injected write fault rollback, rootless `fsck.fat`/`mcopy`, fresh-boot persistence (`EXTM18.EXE`) | Verified green in CI ([Run #65](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47500966843/job/145614665691), Runs #69, #71–#72, #75) |
| **M19** (`v0.2.36`) | Isolated dual-CR3 child processes & `2,048 B` kernel anonymous stdout pipes (`EXTM19.EXE` + `EXTM19C.EXE`) | Verified green in CI ([Run #65](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47500966843/job/145614665691), Runs #69, #71–#72, #75) |
| **M20** (`v0.2.37`) | Pure Ring 3 `USER32.DLL` + `GDI32.DLL` external GUI (`EXTM20.EXE`) + headless QMP PPM P6 verification | Verified green in CI ([Run #66](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47520193394/job/145674612021), Runs #69, #71–#72, #75) |
| **M21** (`v0.2.38`–`v0.2.38c`) | Integrated end-to-end `XXD.EXE` -> pipe -> writable FAT32 -> concurrent thread -> injected faults -> Ring 3 GUI summary -> fresh-boot persistence (`EXTM21.EXE`) | Verified green in CI ([Run #69](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47526285424/job/145693444952), `17/17` steps, `2m 57s`) |
| **M22** (`v0.2.39-m22`) | Freeze i386 at `i386-freeze-v0.2.38c` (`42b154e`), AMD64-first default & policies, reconcile doc/CI drift, harden M21 overlap/backpressure/full-frame teardown (`3x` CI runs), shared-code audit (zero i386 deletions) | Verified green in CI ([Run #70](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47535333407), commit `f1b8414` — public CI result & artifact listings confirmed; sign-in-protected logs not directly inspected) |
| **M23** (`v0.3.0-m23`) | Interactive external GUI input & window routing (`EXTM23.EXE`, PS/2 mouse ring buffer, hit-test, click-to-focus/raise, occlusion clipping, `[X]` close & focus transfer, stale-HWND purge/rejection, `7` QMP screendumps, rename back to Apex OS) | Verified green in CI ([Run #71](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47539760515/job/145735136798), commit `f64f32d` — `19` passed, `1` skipped optional freeze check, `0` failed, `3m 13s`) |
| **M24** (`v0.3.1-m24`) | Kernel blocking scheduler (`sti; hlt; cli` idle halt, FIFO wakeups, `Rip -= 2` pipe restart, deadlock detection), `32`-slot sync objects (Event/Mutex/Semaphore), atomic `WaitForMultipleObjects`, full `stdin`/`stdout`/`stderr` redirection (`EXTM24.EXE`, `EXTM24C.EXE`, unmodified `XXD.EXE` stdin oracle) | Verified green in CI ([Run #72](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47546778262/job/145757052359), commit `dd49763` — `20` passed, `1` skipped optional freeze check, `0` failed, `3m 15s`) |
| **M25** (`v0.3.2-m25`) | Full-volume strict-8.3 FAT32 namespace (subdirs up to depth `8`, dual `FAT1`/`FAT2` + rollback, FSInfo sync, rename/cross-dir move updating `..`, seek/append/truncate, per-process CWD & inheritance, wildcard enumeration, buffered `MSVCRT` file I/O + POSIX fds `3..18`, `EXTM25.EXE`, `EXTM25C.EXE`, `XXD.EXE` subdir oracle, Boot 2 persistence) | Verified green in CI ([Run #75](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47555551138/job/145784847620#step:41:1), commit `2c5e846` — `21` passed, `1` skipped optional freeze check, `0` failed, `2m 58s`, `fsck.fat 4.2` clean `48 files, 312/3828 clusters`) |

## Active Phase: Interactive Application Platform (`M23–M29`, `v0.3.0` – `v0.4.0`)

| Milestone | Target Version | Main Outcome | Status |
| :--- | :--- | :--- | :--- |
| **M23** | **`v0.3.0`** | Interactive external GUI input and window routing (`EXTM23.EXE`, PS/2 mouse queue, hit-test, focus, z-order, occlusion clipping, close-button focus transfer, stale-HWND purge, `7` screendumps) | **Verified green ([Run #71](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47539760515/job/145735136798), `f64f32d`)** |
| **M24** | `v0.3.1` | Blocking synchronization (`Event`, `Mutex`, `Semaphore`, `WaitForMultipleObjects` with timeouts, `sti; hlt; cli` idle halt, deadlock detection) and complete console redirection (`stdin` + `stdout` + `stderr` pipes, non-busy-wait reads/writes, `XXD.EXE` stdin oracle) | **Verified green ([Run #72](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47546778262/job/145757052359), `dd49763`)** |
| **M25** | `v0.3.2` | Practical filesystem namespace and file operations (subdirectories up to depth `8`, create/remove dir, delete, rename & cross-dir move updating `..`, seek/append/truncate, per-process CWD & inheritance, wildcard directory enumeration, buffered `MSVCRT` file I/O; strict 8.3 filenames, ATA PIO, `fsck.fat` clean) | **Verified green ([Run #75](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47555551138/job/145784847620#step:41:1), `2c5e846`)** |
| **M26** | `v0.3.3` | Bitmap-backed GUI rendering (offscreen memory DCs, 32-bpp `BI_RGB` top-down/bottom-up DIBs & compatible bitmaps, `BitBlt`, rectangular `HRGN` clipping, `GetTextExtentPoint32W`) and minimal reusable pure Ring 3 controls (`BUTTON`, `EDIT`, `LISTBOX`, `STATIC`) without `KeUserModeCallback` | **Implemented (`v0.3.3-m26`), pending live CI run** |
| **M27** | `v0.3.4` | Broader, independently verified third-party utility compatibility (`+2` pinned unmodified upstream C utilities beyond `XXD.EXE`, byte-for-byte host reference oracles) | Planned |
| **M28** | `v0.3.5` | Desktop-launched external application workflow (launch external Ring 3 `.EXE` from desktop shell, process file via child utility, save & reopen) **+ mandatory i386 CI smoke reassessment checkpoint** | Planned |
| **M29** | **`v0.4.0`** | Integrated acceptance, failure recovery (corrupt inputs, mid-operation kills, invalid handles, full pipes/disk), and release hardening (`>= 10` consecutive fresh-disk runs, `0` leaked pages/handles) | Planned |

### Milestone 26 (`v0.3.3`) Acceptance Criteria

- Offscreen memory DCs (`CreateCompatibleDC`/`DeleteDC`, separated from window DCs so mismatched destructors fail cleanly), `CreateCompatibleBitmap`, and 32-bpp `BI_RGB` top-down (`biHeight < 0`) & bottom-up (`biHeight > 0`) `CreateDIBSection` returning zeroed user VA buffers (`4 MiB` max bitmap, `8 MiB` per-process cap, `10/10` invalid DIB headers rejected with `*ppvBits = NULL`, `-INT32_MIN` UB guarded).
- Selected-bitmap lifetime rules: reject `DeleteObject` on a selected bitmap, enforce dual-DC selection exclusivity, reject selecting a bitmap into a window DC, and pass a `36x 256x256` (`9 MiB > 8 MiB`) create/write/delete reclamation cycle.
- `BitBlt` across memory-to-memory and memory-to-window DCs supporting `SRCCOPY`, `NOTSRCCOPY`, `SRCINVERT`, forced opaque `0xFF000000` alpha, 64-bit negative-origin clamping, 4-direction overlapping self-blit, and higher-`ZOrder` window occlusion clipping.
- Rectangular clipping regions (`CreateRectRgn` copy semantics after immediate `DeleteObject`, `SelectClipRgn`, `IntersectClipRect`, `GetClipBox`, disjoint `NULLREGION` writing zero pixels) and `GetTextExtentPoint32W`.
- `0xE0` PS/2 extended navigation scancodes (`VK_UP`, `VK_DOWN`, `VK_LEFT`, `VK_RIGHT`, `VK_HOME`, `VK_END`, `VK_PRIOR`, `VK_NEXT`, `VK_DELETE`, numpad Enter).
- Pure Ring 3 child controls (`BUTTON`, `EDIT`, `LISTBOX`, `STATIC`) painted clipped inside `EndPaint` with **zero `KeUserModeCallback`**: disabled click swallow, drag-off capture cancellation, `ES_READONLY` keystroke protection, `VK_TAB` focus cycling + `VK_SPACE` button activation, `LISTBOX` click/Down/PgDn/scrollbar-down/End navigation + overflow (`LB_ERRSPACE`), unhandled key bubbling to parent, and parent-cascaded `DestroyWindow` returning `ERROR_INVALID_WINDOW_HANDLE=1400` on stale child handles.
- Serial-synced headless QMP verification (`tools/run_m26_qmp.py`, `7` PPM P6 screendumps including `WndOverlay` repaint occlusion and full-frame cursor-aware desktop teardown), `0` leaked windows/brushes/DCs/bitmaps/regions/pages, `8/8` M26 PPM + `8/8` M26 log negative self-tests (**`103/103`** total).

### Explicitly Deferred (Not Requirements for `v0.3.0` – `v0.4.0`)

- SMP / APIC / multi-core scheduling and TLB shootdown
- AHCI / DMA storage drivers (keep ATA PIO for this phase)
- Live TCP/IP networking workloads
- Full Wine / Qt user-space frameworks
- WOW64 (32-bit applications on AMD64)
- FAT32 long filenames (LFN — stay on strict 8.3 through `v0.4.0`)
- Multiple drive letters beyond `C:`
- Named synchronization objects, named pipes, and overlapped I/O

### Execution Rules

1. **Vertical slices:** Every milestone lands with an external compiled test application and an independent non-tautological verification oracle (QMP PPM, `fsck.fat`/`mcopy`, or upstream host reference).
2. **Preserve regression gates:** Existing M1–M25 checks remain enabled and required on `main` (never skipped with `continue-on-error`).
3. **Failure semantics first:** Write the bounded policy doc (invalid handles, overflow/backpressure, destroyed objects, rollback) before implementation.
4. **No export-count targets:** Add only the minimal Win32/CRT APIs genuinely exercised by the milestone's target applications.
