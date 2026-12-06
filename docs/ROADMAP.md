# Apex OS Roadmap (`v0.3.0` – `v0.4.0` Interactive Application Platform)

This roadmap records verified milestones through **Milestone 27 (`v0.3.4-m27`)** and tracks the active development phase (**M23–M29**, targeting **`v0.3.0`–`v0.4.0`**) to turn individually verified demonstrations into a dependable interactive application platform.

> **Target Goal by `v0.4.0`:** Boot AMD64, launch an external Ring 3 application from the desktop, interact with multiple windows, process data through child utilities, save the result, and reopen it after reboot—with independent CI verification.

*(All future milestone versions through `v0.4.0` are proposed acceptance targets, not claims of implementation.)*

## Architecture Strategy

- **Primary target:** **AMD64 (`x86_64`)** is the default build architecture (`ARCH ?= amd64`) and the primary target for all new features, external Win32/CRT/GUI compatibility work, and release acceptance.
- **Frozen i386 baseline:** **i386 (`x86-32`)** is frozen at tag **`i386-freeze-v0.2.38c`** (branch `i386-frozen`, commit `42b154e`, [CI Run #69](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47526285424/job/145693444952)). No new features or AMD64 parity are promised; `main` may diverge. At the **M28** reassessment checkpoint (`v0.3.5-m28`), `main` transitioned to **Option 2 (build-only smoke)**: `make ARCH=i386` and `-m32` host tests remain active on every push/PR, while automatic `qemu-system-i386` booting moved to manual `workflow_dispatch` (`docs/CI_POLICY.md`).
- **32-bit apps on AMD64 (WOW64):** Separate architectural program; remains **deferred / undecided**.
- **i386 fix policy:** Only verified security fixes, upstream toolchain reproduction fixes, and baseline documentation corrections are accepted on `i386-frozen`. Zero i386 source files have been deleted.

## Completed & Verified Milestones (`M1–M27`)

| Milestone | Scope | Verification |
| :--- | :--- | :--- |
| **M1–M11** (`v0.2.0`–`v0.2.26`) | Dual-arch bootstrap, PE/DLL loader (`lib/apex_ldr/ldr.c`), strict W^X & `EFER.NXE`, rollback & PT reclamation, dependency cycles, adversarial sweeps, ASan+UBSan + `-m32` fuzzers, `isa-debug-exit` CI harness, first external MinGW-w64 `EXTHELLO.EXE` | Verified green in CI |
| **M12** (`v0.2.27`) | Dynamic `VirtualAlloc`/`VirtualFree`/`VirtualProtect`, Process Heap, runtime `LoadLibraryA`/`GetProcAddress`/`FreeLibrary` (`EXTM12.EXE`) | Verified green in CI |
| **M13** (`v0.2.28`) | Read-only FAT32 file input & `MSVCRT.DLL` CRT-linked target (`EXTCKSUM.EXE`, `CRC32=0xF1DB3B08`) | Verified green in CI |
| **M14** (`v0.2.29`, flake fix `v0.2.38b`) | Uniprocessor `200 Hz` PIT Ring 3 preemption (`FXSAVE`/`FXRSTOR`, per-thread `TEB64` `GS_BASE`), IRQL spinlocks (`PREEMPT64`) | Verified green in CI ([Run #68](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47524857618/job/145689021432), [Run #69](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47526285424/job/145693444952)) |
| **M15** (`v0.2.30`, fallbacks `v0.2.32`) | i386 3-level PAE paging & hardware NX enforcement (`pentium3,+nx`, `pentium3` fallback, `pentium` no-PAE halt) | Verified green in CI ([Run #69](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47526285424/job/145693444952)) |
| **M16** (`v0.2.31`–`v0.2.32`) | Unmodified third-party `vim/src/xxd/xxd.c` (`v9.1.1616`, `XXD.EXE`) with strict byte-for-byte output oracle | Verified green in CI ([Run #69](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47526285424/job/145693444952), Runs #71–#72, #75, #79, #84) |
| **M17** (`v0.2.33`–`v0.2.34`) | Preemptive heap & coordinated dynamic-loader concurrency (`EXTM17.EXE`, `LOADING`/`UNLOADING` rules) | Verified green in CI ([Run #69](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47526285424/job/145693444952), Runs #71–#72, #75, #79, #84) |
| **M18** (`v0.2.35`–`v0.2.35h`) | Writable FAT32 `\APEX\<8.3>` files, FSInfo sync, injected write fault rollback, rootless `fsck.fat`/`mcopy`, fresh-boot persistence (`EXTM18.EXE`) | Verified green in CI ([Run #65](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47500966843/job/145614665691), Runs #69, #71–#72, #75, #79, #84) |
| **M19** (`v0.2.36`) | Isolated dual-CR3 child processes & `2,048 B` kernel anonymous stdout pipes (`EXTM19.EXE` + `EXTM19C.EXE`) | Verified green in CI ([Run #65](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47500966843/job/145614665691), Runs #69, #71–#72, #75, #79, #84) |
| **M20** (`v0.2.37`) | Pure Ring 3 `USER32.DLL` + `GDI32.DLL` external GUI (`EXTM20.EXE`) + headless QMP PPM P6 verification | Verified green in CI ([Run #66](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47520193394/job/145674612021), Runs #69, #71–#72, #75, #79, #84) |
| **M21** (`v0.2.38`–`v0.2.38c`) | Integrated end-to-end `XXD.EXE` -> pipe -> writable FAT32 -> concurrent thread -> injected faults -> Ring 3 GUI summary -> fresh-boot persistence (`EXTM21.EXE`) | Verified green in CI ([Run #69](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47526285424/job/145693444952), `17/17` steps, `2m 57s`) |
| **M22** (`v0.2.39-m22`) | Freeze i386 at `i386-freeze-v0.2.38c` (`42b154e`), AMD64-first default & policies, reconcile doc/CI drift, harden M21 overlap/backpressure/full-frame teardown (`3x` CI runs), shared-code audit (zero i386 deletions) | Verified green in CI ([Run #70](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47535333407), commit `f1b8414` — public CI result & artifact listings confirmed; sign-in-protected logs not directly inspected) |
| **M23** (`v0.3.0-m23`) | Interactive external GUI input & window routing (`EXTM23.EXE`, PS/2 mouse ring buffer, hit-test, click-to-focus/raise, occlusion clipping, `[X]` close & focus transfer, stale-HWND purge/rejection, `7` QMP screendumps, rename back to Apex OS) | Verified green in CI ([Run #71](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47539760515/job/145735136798), commit `f64f32d` — `19` passed, `1` skipped, `0` failed, `3m 13s`) |
| **M24** (`v0.3.1-m24`) | Kernel blocking scheduler (`sti; hlt; cli` idle halt, FIFO wakeups, `Rip -= 2` pipe restart, deadlock detection), `32`-slot sync objects (Event/Mutex/Semaphore), atomic `WaitForMultipleObjects`, full `stdin`/`stdout`/`stderr` redirection (`EXTM24.EXE`, `EXTM24C.EXE`, unmodified `XXD.EXE` stdin oracle) | Verified green in CI ([Run #72](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47546778262/job/145757052359), commit `dd49763` — `20` passed, `1` skipped, `0` failed, `3m 15s`) |
| **M25** (`v0.3.2-m25`) | Full-volume strict-8.3 FAT32 namespace (subdirs up to depth `8`, dual `FAT1`/`FAT2` + rollback, FSInfo sync, rename/cross-dir move updating `..`, seek/append/truncate, per-process CWD & inheritance, wildcard enumeration, buffered `MSVCRT` file I/O + POSIX fds `3..18`, `EXTM25.EXE`, `EXTM25C.EXE`, `XXD.EXE` subdir oracle, Boot 2 persistence) | Verified green in CI ([Run #75](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47555551138/job/145784847620#step:41:1), commit `2c5e846` — `21` passed, `1` skipped, `0` failed, `2m 58s`, `fsck.fat 4.2` clean `48 files, 312/3828 clusters`) |
| **M26** (`v0.3.3-m26`) | Offscreen memory DCs, 32-bpp `BI_RGB` top-down/bottom-up DIBs & compatible bitmaps (`4 MiB`/`8 MiB` user VA `NX`), `BitBlt`, rectangular `HRGN` clipping, `GetTextExtentPoint32W`, `0xE0` PS/2 extended navigation scancodes, pure Ring 3 child controls (`BUTTON`/`EDIT`/`LISTBOX`/`STATIC`, zero `KeUserModeCallback`), chronological key/mouse delivery & immediate `WM_CHAR` (`EXTM26.EXE`, `7` QMP screendumps) | Verified green in CI ([Run #79](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47577476149/job/145853999553), commit `37fbf62` — `23` passed, `1` skipped, `0` failed, `3m 50s` wf / `3m 47s` job, `0` leaks) |
| **M27** (`v0.3.4-m27`) | Two additional pinned unmodified upstream C CLI utilities (`madler/zlib` `v1.3.2` `MINIGZIP.EXE`, `mity/md4c` `v0.6.0` `MD2HTML.EXE`) alongside `XXD.EXE`, `+7` `MSVCRT.DLL` exports (`159` / `331` total unique), `POOL64_SIZE` `1 MiB`, `CRT_HEAP_ARENA_SZ` `2 MiB`, 3-utility pipe chain, `4` negative error-exit + `stderr` tests, `11/11` native host `gcc` byte-for-byte oracle parity, Boot 2 persistence (`EXTM27.EXE`) | Verified green in CI ([Run #84](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47594243951/job/145907414005), commit `eaffab9` — `25` passed, `1` skipped, `0` failed, `3m 53s` wf / `3m 49s` job, `fsck.fat 4.2` `70 files, 433/3828 clusters`, `0` leaks) |

## Active Phase: Interactive Application Platform (`M23–M29`, `v0.3.0` – `v0.4.0`)

| Milestone | Target Version | Main Outcome | Status |
| :--- | :--- | :--- | :--- |
| **M23** | **`v0.3.0`** | Interactive external GUI input and window routing (`EXTM23.EXE`, PS/2 mouse queue, hit-test, focus, z-order, occlusion clipping, close-button focus transfer, stale-HWND purge, `7` screendumps) | **Verified green ([Run #71](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47539760515/job/145735136798), `f64f32d`)** |
| **M24** | `v0.3.1` | Blocking synchronization (`Event`, `Mutex`, `Semaphore`, `WaitForMultipleObjects` with timeouts, `sti; hlt; cli` idle halt, deadlock detection) and complete console redirection (`stdin` + `stdout` + `stderr` pipes, non-busy-wait reads/writes, `XXD.EXE` stdin oracle) | **Verified green ([Run #72](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47546778262/job/145757052359), `dd49763`)** |
| **M25** | `v0.3.2` | Practical filesystem namespace and file operations (subdirectories up to depth `8`, create/remove dir, delete, rename & cross-dir move updating `..`, seek/append/truncate, per-process CWD & inheritance, wildcard directory enumeration, buffered `MSVCRT` file I/O; strict 8.3 filenames, ATA PIO, `fsck.fat` clean) | **Verified green ([Run #75](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47555551138/job/145784847620#step:41:1), `2c5e846`)** |
| **M26** | `v0.3.3` | Bitmap-backed GUI rendering (offscreen memory DCs, 32-bpp `BI_RGB` top-down/bottom-up DIBs & compatible bitmaps, `BitBlt`, rectangular `HRGN` clipping, `GetTextExtentPoint32W`) and minimal reusable pure Ring 3 controls (`BUTTON`, `EDIT`, `LISTBOX`, `STATIC`) without `KeUserModeCallback` | **Verified green ([Run #79](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47577476149/job/145853999553), `37fbf62`)** |
| **M27** | `v0.3.4` | Broader, independently verified third-party utility compatibility (`+2` pinned unmodified upstream C utilities beyond `XXD.EXE`: `madler/zlib` `v1.3.2` `MINIGZIP.EXE` & `mity/md4c` `v0.6.0` `MD2HTML.EXE`, byte-for-byte native host `gcc` reference oracles, Boot 2 persistence) | **Verified green ([Run #84](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47594243951/job/145907414005), `eaffab9`)** |
| **M28** | `v0.3.5` | Desktop-launched external application workflow (`\APEX\EXTM28.EXE` — **APEX DOC STUDIO** — launched from Start menu, chaining `MD2HTML.EXE`/`MINIGZIP.EXE`/`XXD.EXE`, persisting `C:\M28\*`, cold-boot Boot 2 reopen, `12` PPMs + host `gcc` oracles) **+ mandatory i386 CI smoke reassessment (Option 2)** | **Implemented (`v0.3.5-m28`), pending live CI run** |
| **M29** | **`v0.4.0`** | Integrated acceptance, failure recovery (corrupt inputs, mid-operation kills, invalid handles, full pipes/disk), and release hardening (`>= 10` consecutive fresh-disk runs, `0` leaked pages/handles) | Planned |

### Milestone 28 (`v0.3.5`) Acceptance Criteria

- **Interactive Desktop External Launcher (`public/include/apex_win32k.h`, `windows/core/win32k.c`, `shell/desktop.c`, `base/setup/oobe_gui.c`, `base/ntos/init/main64.c`):**
  - `ShellRegisterExternalLauncher` / `ShellLaunchExternalApp` bridge (`STATUS_NOT_SUPPORTED` on i386).
  - Start menu expanded cleanly from `6` to `8` items (`Doc Studio (PE64)`, `Probe Missing App`, `Exit to Serial`) with zero change to closed-desktop `800x600` baseline pixels used by M20/M21/M23/M26.
  - Queued PS/2 input consumption in OOBE welcome, Winlogon, and `ShellRunInteractiveDesktop`, preserving & restoring `Win32kGetActiveWindow()` and re-enabling interrupts (`sti`) around external Ring 3 execution.
  - Pre/post kernel snapshot accounting (`pages`, `windows`, Ring 3 GDI objects `win`/`brush`/`dc`/`bmp`/`rgn`, `files`, `finds`, `pipes`, `procs`, `sync`); non-clean exits taint `g_BootAllTestsPass64`.
- **External Application (`\APEX\EXTM28.EXE`, `apps/ext_compat/ext_m28.c`):**
  - Pure Ring 3 MinGW-w64 PE32+ Windows subsystem binary (`43` imports resolved strictly against existing `KERNEL32`/`USER32`/`GDI32` exports — **zero new DLL exports**, `331` unique unchanged; `13` images audited by `tools/check_pe64_imports.py`).
  - `9` pure Ring 3 child controls (`STATIC`, `LISTBOX`, `EDIT`, `5x BUTTON`) + `2` top-down 32-bpp `BI_RGB` DIB previews (status swatch + 3-stage pipeline tile bar), zero `KeUserModeCallback`.
  - Runs unmodified upstream `MD2HTML.EXE` (`--github`), `MINIGZIP.EXE` (`-c -6` and `-d -c` exact round-trip), and `XXD.EXE` (`-l 48`) over blocking `stdin`/`stdout`/`stderr` pipes (`> 2,048 B` via concurrent worker threads).
  - Persists `5` strict-8.3 files in `C:\M28\*` (`DOC.HTM`, `DOC.GZ`, `HDR.HEX`, `NOTE.TXT`, `STATE.TXT` with IEEE CRC-32s), verifies negative error recovery inside both the app (`Bad Input` -> `MD2HTML.EXE \M28\MISSING.MD`) and the desktop shell (`Probe Missing App` -> `\APEX\NOAPP.EXE`).
- **Independent Dual-Boot Verification (`tools/run_m28_qmp.py`, `tools/verify_qemu_log.sh --m28`):**
  - **Boot 1:** launch from Start menu -> select preset 1 -> type `m28ok` -> `Run Pipeline` -> `Save C:\M28` -> `Bad Input` -> close via `[X]` -> bit-exact `800x600` cursor-aware desktop restore -> probe `\APEX\NOAPP.EXE` -> exit cleanly (`isa-debug-exit` `33`).
  - **Boot 2 (cold reboot on mutated disk):** launch from Start menu -> `Reopen Saved` (CRC-32 & cross-boot `state_crc` parity) -> close via pure Ring 3 `Close` button -> bit-exact `800x600` cursor-aware desktop restore -> exit cleanly (`33`).
  - `12` QMP PPM P6 screendumps (`m28-desktop-workflow-artifacts`), rootless `fsck.fat -n`, `mcopy` extraction, native host `gcc` byte-for-byte oracle parity, and `10/10` QMP/oracle + `10/10` log negative self-tests (**`139/139`** total).
- **Mandatory i386 CI Smoke Reassessment Checkpoint (`docs/CI_POLICY.md` §4):**
  - Formally execute **Option 2 (build-only smoke on `main`)**: retain `make ARCH=i386` and `-m32` host tests on every push/PR; move `qemu-system-i386` 3-boot runtime (`56s`) to manual `workflow_dispatch`; disclose in `README.md`, `docs/STATUS.md`, and `docs/CI_POLICY.md` in the same commit.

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
2. **Preserve regression gates:** Existing AMD64 M1–M27 checks remain enabled and required on `main` (never skipped with `continue-on-error`).
3. **Failure semantics first:** Write the bounded policy doc (invalid handles, overflow/backpressure, destroyed objects, rollback) before implementation.
4. **No export-count targets:** Add only the minimal Win32/CRT APIs genuinely exercised by the milestone's target applications.
