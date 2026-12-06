# Apex OS Component Maturity Matrix (`v0.4.1` Candidate)

This document summarizes the build, host-test, and QEMU guest-runtime status of **Apex OS** as of **Milestone 30.1 (`v0.4.1` AMD64 Developer Preview candidate — planned roadmap deviation)**.

## Implemented vs. Verified vs. Published Boundary

| Stage | Current State |
| :--- | :--- |
| **Implemented (in source tree)** | M1–M30 core **plus** M30.1 (`v0.4.1`) interactive desktop polish: PS/2 modifier & chord driver (`Shift`/`CapsLock`/`Ctrl`/`Alt`/`Super`/`F1`–`F12`), system key combos (`Win`/`Ctrl+Esc`, `Alt+Tab`, `Alt+F4`, `Ctrl+Alt+Del`, `Shift+F10`/`Menu`), double-buffered 6-item right-click desktop context menu, live MC146818 CMOS RTC analog/digital Clock & stopwatch + Security dialog (`apps/clock_app.c`), clickable release-mode taskbar `HH:MM` UTC chip, `clock` serial command, updated M30.1 qualification/log checks, and `tools/publish_v041_release.sh` (with `tools/publish_v040_release.sh` preserved). |
| **Verified (live GitHub Actions CI)** | M1–M30 **`v0.4.0` candidate** verified green at commit **`26a8cb7` ([CI Run #93](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47656629110) — `31` passed, `2` skipped, `0` failed; `3m 47s` job / `3m 51s` wf; `9` artifacts)** and prior Run #92 (`ebf019b`, `31/2/0`). `M30-T03` archival repo verified live (`SEASONINREVERSES/apex-os-i386` tag `i386-freeze-v0.2.38c` → `42b154e`). **M30.1 (`v0.4.1`) offline checks passed locally; live CI qualification is PENDING push.** |
| **Published (tagged GitHub prerelease)** | **Neither `v0.4.0` nor `v0.4.1` is tagged inside this patch.** `v0.4.0` can be published from Run #93 (`26a8cb7`) via `tools/publish_v040_release.sh`; `v0.4.1` awaits live CI qualification before `tools/publish_v041_release.sh`. |

> **CI Evidence & Verification Boundary:**
> - **M28 (`v0.3.5-m28`, commit `4421aa4` — latest verified CI baseline):** [CI Run #87](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47623642065/job/146000082684) verified green (**`26` passed, `2` skipped** manual-dispatch i386 steps, **`0` failed**; job `3m 5s`, workflow `3m 8s`; `[CHECK_PE64_IMPORTS] PASS (13 image(s), 583 imports resolved cleanly)`; `[M28_QMP_SELF_TEST] PASS (10/10 negative PPM & oracle mutations rejected)`; `[M28_QMP:boot1] PASS (start_delta=48706, edit_delta=229, restored_px=479736, cursor_delta=44, err_delta=1354)`; `[M28_QMP:boot2] PASS (edit_delta=229, restored_px=479736, cursor_delta=44)`; `[M28_FSCK] PASS (77 files, 450/3828 clusters, 13.20 MiB free)`; `[M28_ORACLE] PASS: 5/5 desktop-saved C:\M28 artifacts verified (DOC.HTM=4915B:62410B5E, DOC.GZ=2086B:8964B03E os=10/3-diff=1B, HDR.HEX=204B:E08EA347, NOTE.TXT=19B exact, STATE.TXT crc=D4556656)`; `[HARNESS_SELF_TEST_M28] PASS (10/10)`; `[SHELL_RETURN] ... win=0 brush=0 dc=0 bmp=0 rgn=0 files=0 finds=0 pipes=0 procs=0 sync=0 pg_delta=0 wnd_cnt=2->2 clean=1`; `[SHELL_LAUNCH_ERR] path=\APEX\NOAPP.EXE status=0x00000000C0000034 leaks=0`; `6` uploaded artifacts: `m20` `74.8 KB`, `m21` `116 KB`, `m23` `180 KB`, `m26` `177 KB`, `m28` `438 KB`, `qemu-guest-logs` `7.8 KB`).
> - **M27 (`v0.3.4-m27`, commit `eaffab9`):** [CI Run #84](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47594243951/job/145907414005) verified green (`25/1/0`, workflow `3m 53s`, job `3m 49s`, `11/11` host `gcc` oracle byte-for-byte parity, `fsck.fat 4.2` `70 files, 433/3828 clusters`).
> - **M26 (`v0.3.3-m26`, commit `37fbf62`):** [CI Run #79](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47577476149/job/145853999553) verified green (`23/1/0`, `3m 50s` wf / `3m 47s` job, `7` PPMs, `0` leaks).
> - **M25 (`v0.3.2-m25`, commit `2c5e846`):** [CI Run #75](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47555551138/job/145784847620#step:41:1) verified green (`21/1/0`, `2m 58s`, `fsck.fat 4.2` `48 files, 312/3828 clusters`).
> - **M24 (`v0.3.1-m24`, commit `dd49763`):** [CI Run #72](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47546778262/job/145757052359) verified green (`20/1/0`, `3m 15s`).
> - **M23 (`v0.3.0-m23`, commit `f64f32d`):** [CI Run #71](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47539760515/job/145735136798) verified green (`19/1/0`, `3m 13s`).
> - **M22 (`v0.2.39-m22`, commit `f1b8414`):** [CI Run #70](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47535333407) succeeded.
> - **M1–M21 (`v0.2.38c`, commit `42b154e`, deprecated frozen i386 baseline):** [CI Run #69](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47526285424/job/145693444952) verified green (`17/17` steps in `2m 57s`).
> - **M29 (`v0.4.0-rc1`, commit `1a9725d` — latest verified CI baseline):** [CI Run #91](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47635646610) ([job](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47635646610/job/146038055725)) verified green (**`28` passed, `2` skipped**, **`0` failed**; job `3m 35s`, workflow `3m 40s`; `[CHECK_PE64_IMPORTS] PASS (15 image(s), 648 imports resolved cleanly)`; `[M29_PASS] sentinel=64:978576E4 missing=6 utils=6 pipes=4 bounds=24 leak_rc=7 fault_rc=C0000005 cycles=5/5 leaks=0`; `[M29_PERSIST] PASS sentinel=64:978576E4 temps_absent=7/7 leaks=0`; `[M29_FSCK] PASS (75 files, 457/3828 clusters)`; `[M29_HARNESS_SELF_TEST] PASS (6/6)`; `[HARNESS_SELF_TEST_M29] PASS (10/10)`; `7` uploaded artifacts including `m29-release-hardening-artifacts` `7.66 KB`).
> - **M30 (`0.4.0` candidate, initial `ebf019b`):** [CI Run #92](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47649768873) ([job](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47649768873/job/146082882616)) verified green (`31/2/0`, `3m 46s` job / `3m 49s` wf, `9` artifacts).
> - **M30 (`0.4.0` GUI flicker-fix candidate, `26a8cb7` — latest verified CI baseline):** [CI Run #93](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47656629110) ([job](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47656629110/job/146104446313)) verified green (**`31` passed, `2` skipped, `0` failed**; job `3m 47s`, workflow `3m 51s`, M30 step `25s`; `m30-release-bundle` `11.5 MB`). Live `M30-T03` archival repo verification passed against `https://github.com/SEASONINREVERSES/apex-os-i386.git`.
> - **M30.1 (`0.4.1` candidate, current working tree — planned roadmap deviation):** Implemented and offline compile/self-tested (`ARCH=amd64` + `ARCH=i386`, `9/9` bundle, `6/6` qual, `12/12` M30/M30.1 log); **live CI qualification PENDING push**.

## Four-Tier Support Policy Summary

1. **Supported & tested:** **AMD64 (`x86_64`)** is the sole actively developed kernel (`Makefile`: `ARCH ?= amd64`), including the `331`-export PE32+ DLL subset (`KERNEL32`/`MSVCRT`/`USER32`/`GDI32`), desktop-launched **APEX DOC STUDIO** (`EXTM28.EXE`), pinned unmodified upstream utilities (`XXD.EXE`, `MINIGZIP.EXE`, `MD2HTML.EXE`), M1–M29 regression & hardening checks, and host 64-bit ASan+UBSan + `-m32` shared/PE32 tests.
2. **Deprecated & preserved separately:** The standalone **i386 (`x86-32`)** kernel is formally **deprecated**. Preserved verbatim at annotated tag **`i386-freeze-v0.2.38c`** (branch `i386-frozen`, commit `42b154e`, [CI Run #69](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47526285424/job/145693444952)) and exported via `tools/export_i386_preservation_repo.sh` into a separate **archival** repository (`SEASONINREVERSES/apex-os-i386`, pending push). Later i386-related commits on `main` are **not** included in the frozen baseline. Under Option 2 (`docs/CI_POLICY.md`), `make ARCH=i386` remains on push/PR through `v0.4.0`, while automatic `qemu-system-i386` boots remain retired (manual `workflow_dispatch` only). Zero i386 source files deleted.
3. **Planned, not currently supported:** **32-bit x86 PE32 user-mode applications on the AMD64 kernel** (`docs/PE32_ON_AMD64_COMPATIBILITY_PLAN.md`). Working PE32 execution is **not** a `v0.4.0` release requirement.
4. **Outside this milestone:** 32-bit kernel drivers (`.sys`), broad arbitrary Windows binary compatibility, `ucrtbase.dll`, Wine/Qt runtimes, SMP/APIC, AHCI/NVMe DMA, live TCP/IP workloads, FAT32 LFN, multiple drive letters beyond `C:`, named sync/pipes, overlapped I/O, TLS callbacks, and Ring 3 `.pdata`/`.xdata` SEH unwinding.

## 1. Architecture & Build Coverage

| Component | amd64 (Active Sole Target) | i386 (Deprecated / Frozen at `v0.2.38c`) | Verification |
| :--- | :--- | :--- | :--- |
| Multiboot v1 -> Protected (PAE) / Long Mode bootstrap | Verified | Verified on frozen tag (`PAE+NX`, `PAE-no-NX`, `no-PAE` halt); manual dispatch on `main` | `qemu-system-x86_64` on every push; `qemu-system-i386` on tag/manual dispatch |
| Freestanding GCC + MinGW-w64 kernel & PE builds | Verified (`RELEASE` + `RELAY=1`) | Build-only smoke (`make ARCH=i386` retained through `v0.4.0`) | CI Runs #69–#72, #75, #79, #84, #87 |
| FAT32 disk image & Registry Hive (`SYSTEM.HIV`) | Verified | Verified (`7` keys, `20` values, `1,452 B`) | `tools/mkdisk.py`, `host_mkhive --verify`, guest mount |
| TJF journaled FS (USA fixup, torn-write, ARIES WAL) | Verified (`3/3`) | Verified on frozen tag (`3/3`) | `host_tjfutil` + guest `[TJF]` PASS |
| Security Reference Monitor (DACL/SACL/Deny precedence) | Verified (`4/4`) | Verified on frozen tag (`4/4`) | Guest `[SE]` PASS |
| COM `IUnknown` vtable ABI self-test | N/A | Verified on frozen tag (`3/3`) | Guest `[COM]` PASS on `i386` |

## 2. Memory Management & Protection

| Capability | amd64 (Active Sole Target) | i386 (Deprecated / Frozen) | Notes |
| :--- | :--- | :--- | :--- |
| Strict W^X image loading & allocation rejection | Verified | Verified on frozen tag | RWX sections, direct RWX `VirtualAlloc`/`VirtualProtect`, and pairwise page-rounded overlaps rejected |
| Hardware NX enforcement | Verified (`EFER.NXE`, bit 63) | Verified on frozen tag (PAE `CR4.PAE=1`, `EFER.NXE=1`) | `docs/I386_MEMORY_PROTECTION_POLICY.md` |
| Dynamic `VirtualAlloc`/`VirtualFree`/`VirtualProtect` & Process Heap | Verified (`[EXTM12_64]`) | Deprecated (not planned) | 64 KiB user VA allocation, atomic `Mm64ProtectUserRegion`, `POOL64_SIZE` `1 MiB` |
| Mid-process failure rollback & PT reclamation | Verified (`[ROLLBACK64]`, `[ADV64]`) | Partial (VAD/frame free) | Sweeps alloc (`0..15`), map (`0..5`), and protect (`0..2`) across 2 MiB PD boundary with `0` leaked frames |
| User-pointer `APEX_TRY` + `ProbeForRead`/`Write` boundary | **Hardened in `v0.4.0-rc1`** | Frozen | Standardized `ERROR_INVALID_PARAMETER (87)` for `NULL`/`""` vs `ERROR_NOACCESS (998)` for non-NULL unmapped/kernel VAs across 9 `KERNEL32` path wrappers + kernel syscalls |
| Ring 3 fault isolation (`#PF` -> `0xC0000005`) | **Hardened in `v0.4.0-rc1`** | Frozen | Faulting child terminated alone (`EXTM29L.EXE --fault`) with `0` leaked handles/GDI/pages |

## 3. PE Loader, CRT, Preemption, Sync, Storage, GUI & External Compatibility

| Capability | amd64 (Active Sole Target) | i386 / PE32 Status | Notes |
| :--- | :--- | :--- | :--- |
| Shared `lib/apex_ldr/ldr.c` bounds & overflow safety | Verified (64-bit ASan+UBSan) | **Active (`-m32` host, independent of i386 kernel)** | `host_ldrtest` + `host_ldrfuzz` (`20,000` ops each) |
| Raw PE32 loader `base/ntos/mm/pe.c` (`apex_pe.h`) | N/A (future `PE32_ON_AMD64`) | **Active (`host_pe32test` 64-bit ASan + `-m32`)** | Retained in Bucket **B3/B4** for future PE32-on-AMD64 |
| Runtime DLL loading (`LoadLibraryA`/`GetProcAddress`/`FreeLibrary`) | Verified (`[EXTM12_64]`, `[DEPS64]`) | Deprecated on i386 | Ring 3 `DllMain` outside kernel locks, atomic `LOADING`->`LOADED` commit/rollback |
| Timer-driven preemption & IRQL locking | Verified (`[PREEMPT64]`, uniprocessor) | Cooperative (frozen) | PIT IRQ0 (`200 Hz`), `FXSAVE`/`FXRSTOR`, per-thread `TEB64` `IA32_GS_BASE` |
| Unmodified third-party CLI utilities (`XXD`, `MINIGZIP`, `MD2HTML`) | **Verified** (Runs #69–#84, #87) | Deprecated on i386 | Zero source patches; `11/11` native host `gcc` byte-for-byte oracle parity |
| Preemptive heap & dynamic-loader concurrency (`EXTM17.EXE`) | Verified (Runs #69–#87) | Deprecated on i386 | `CRITICAL_SECTION` + Process Heap locks |
| Dual-CR3 child processes, blocking sync & stdio pipes (`EXTM19`, `EXTM24`) | Verified (Runs #65–#87) | Deprecated on i386 | `32`-slot Event/Mutex/Semaphore, `sti; hlt; cli` idle halt, deadlock detection, `2,048 B` `stdin`/`stdout`/`stderr` pipes |
| Full-volume strict-8.3 writable FAT32 (`EXTM18`, `EXTM25`) | Verified (Runs #65–#87) | Read-only (frozen) | Subdirs depth `<= 8`, dual `FAT1`/`FAT2` rollback, FSInfo sync, rename/move, CWD, `fsck.fat 4.2` clean |
| External Ring 3 bitmap GUI, input routing & controls (`EXTM20`, `EXTM21`, `EXTM23`, `EXTM26`) | Verified (Runs #66–#87) | Kernel shell only (frozen) | Shadow SSDT64 `32` DCs, `16` DIBs, `16` `HRGN`s, pure Ring 3 `BUTTON`/`EDIT`/`LISTBOX`/`STATIC`, zero `KeUserModeCallback` |
| Desktop-launched external app workflow (`EXTM28.EXE` — **APEX DOC STUDIO**) | **Verified** ([Run #87](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47623642065/job/146000082684), `4421aa4`) | Returns `STATUS_NOT_SUPPORTED` | `v0.4.0` integrated release acceptance scenario: `12` QMP PPMs, `5/5` host `gcc` oracle match, `fsck.fat` `77 files, 450/3828 clusters`, cold-boot reopen, `0` leaks |
| Negative-path & lifecycle hardening (`EXTM29.EXE` + `EXTM29L.EXE`) | **Implemented (`v0.4.0-rc1`, pending CI)** | Deprecated on i386 | `6` missing file/exe, `6` utility negative args/malformed inputs, `4` pipe EOF/broken (`109`)/closed/0B, `24` invalid handle/pointer/W^X/unsupported (`50`) checks, leak-on-exit (`rc=7`) & faulting child (`0xC0000005`) reclaim, `5x` full lifecycle cycles, Boot 2 persistence, `fsck.fat -n` + sentinel oracle (`docs/RELEASE_HARDENING_M29_POLICY.md`) |

## 4. Exported Compatibility Surface & Negative Self-Tests (`v0.4.0-rc1`)

- **PE32+ DLL exports (`331` total unique exports — unchanged across M27, M28, and M29):** `KERNEL32.DLL` (`108`), `MSVCRT.DLL` (`159`; `CRT_HEAP_ARENA_SZ` `2 MiB`), `USER32.DLL` (`42`; no cross-import on `GDI32.DLL`), `GDI32.DLL` (`22`; strictly `2` PE sections `.text` + `.edata`).
- **Declarative `.spec` stub exports (`host_specgen`):** `116` stubs (`ntdll.dll`: `18`, `user32.dll`: `26`, `kernel32.dll`: `28`, `gdi32.dll`: `16`, `advapi32.dll`: `11`, `ws2_32.dll`: `17`).
- **Static import audit (`tools/check_pe64_imports.py`):** **`15` PE32+ images** (M28's `13` verified images + `EXTM29.EXE` + `EXTM29L.EXE`).
- **Built-in kernel-linked apps (`apps/*.c`):** `15` entrypoints across `8` files (+ `AppRunClockApp`, `AppRunSecurityDialog` in `apps/clock_app.c`).
- **Negative mutation self-tests (`182/182` total; `173/173` automatic on `main` + `9/9` i386 manual dispatch):** Previous `146/146` auto (M1–M29) + **`9/9` M30 bundle** + **`6/6` M30 qual oracle** + **`12/12` M30/M30.1 log** + `4/4` i386 PAE+NX + `5/5` i386 CPU fallback.
- **Explicit Boot-Banner Note:** Immutable frozen tag `i386-freeze-v0.2.38c` (`42b154e`) preserves historical `Auberon-OS v0.2.33` banner verbatim; `main` displays `Apex OS v0.4.0-rc1 (amd64 Graphical Server)` and `Apex OS v0.4.0-rc1 (Deprecated i386 Baseline Build)`.
