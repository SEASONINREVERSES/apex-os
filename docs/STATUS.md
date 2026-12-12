# Apex OS / Ape X Component Maturity Matrix (`v0.4.1` / `M31`–`M42` Verified + `M43` Release Hardening)

This document summarizes the build, host-test, and QEMU guest-runtime status of **Apex OS / Ape X** as of **Milestone 30.1 (`v0.4.1`, verified live in CI Run #94)** plus **Milestone 31** baseline, 3-tier CI, and ReactOS reuse-control housekeeping (`VERSION` held at **`0.4.1`** pending tag/bump confirmation).

## Implemented vs. Verified vs. Published Boundary

| Stage | Current State |
| :--- | :--- |
| **Implemented (in source tree)** | Verified M1–M30.1 (`v0.4.1`) kernel/desktop/runtime **plus** **M31** housekeeping (`0` `.c`/`.h`/`.S`/`Makefile` files modified): ReactOS revision pin `9425bc517909906e8299c99653e2558c618a48bd` in `third_party/UPSTREAM_MANIFEST.json`, `tools/verify_m31_reuse_controls.py` (`8/8` negative self-tests), `tools/fetch_reactos_pin.sh`, `.github/workflows/nightly.yml`, `.github/workflows/release-candidate.yml`, and 5 M31 engineering docs (`REUSE_POLICY.md`, `UPSTREAM_INVENTORY.md`, `INFRA_INVENTORY_M31.md`, `QUALIFICATION_PROFILES.md`, `M31_BASELINE_REPORT.md`). |
| **Verified (live GitHub Actions CI)** | M1–M30.1 **`v0.4.1`** verified green at commit **`8853b08` ([CI Run #94](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47659446191) / [job](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47659446191/job/146113366360) — `31` passed, `2` skipped, `0` failed; `3m 59s` job / `4m 4s` wf; M30.1 step `23s`; `9` artifacts incl. `11.5 MB` `m30-release-bundle`)**. `M30-T03` archival repo verified live (`SEASONINREVERSES/apex-os-i386`, tag `i386-freeze-v0.2.38c` → `42b154e`, `68` ancestry commits). **M31 offline checks & double-build reproducibility (`M31-T04`) passed locally; live post-push CI (`M31-T02`/`M31-T06`) is PENDING push.** |
| **Published (tagged GitHub prerelease)** | **Neither `v0.4.0` nor `v0.4.1` is auto-tagged by patch scripts.** Publish `v0.4.0` from Run #93 (`26a8cb7`) via `tools/publish_v040_release.sh`, or `v0.4.1` from Run #94 (`8853b08`) via `tools/publish_v041_release.sh`. |

> **Verified Live CI History:**
> - **M38 (`15dea85`, `VERSION=0.4.1` — LATEST VERIFIED CI BASELINE):** [CI Job](https://github.com/SEASONINREVERSES/apex-os/actions/runs/48069569061/job/147488486108) — **`39` passed, `2` skipped, `0` failed** (`4m 28s` job / `4m 32s` wf; `Verify M38` `1s` PASS: `6/6` self-test, `57/57` `host_m38test` incl. live PE32+ `SHLWAPI.DLL` + `VERSION.DLL`, `[VERIFY_QEMU_M38] PASS`).
> - **M37 (`7d0243e`, `VERSION=0.4.1` — LATEST VERIFIED CI BASELINE):** [CI Job](https://github.com/SEASONINREVERSES/apex-os/actions/runs/48065008241/job/147472635872) — **`38` passed, `2` skipped, `0` failed** (`4m 32s`; `Verify M37` `1s` PASS: `6/6` self-test, `41/41` `host_m37test`, `[VERIFY_QEMU_M37] PASS`).
> - **M32 (`a65c425`, `VERSION=0.4.1` — LATEST VERIFIED CI BASELINE):** [CI Job](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47971123435/job/147157193198) — **`33` passed, `2` skipped, `0` failed** (`4m 15s` job / `4m 19s` wf; `Verify M32 driver foundation` `2s` PASS: `6/6` self-test, `68/68` ASan+UBSan `host_m32test`, `[VERIFY_QEMU_M32] PASS`).
> - **M31 (`066c02f`, `VERSION=0.4.1`):** [CI Run #97](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47801748869/job/146569291859) — **`32` passed, `2` skipped, `0` failed** (`3m 55s`).
> - **M30.1 (`v0.4.1`, commit `8853b08`):** [CI Run #94](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47659446191) ([job](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47659446191/job/146113366360)) — **`31` passed, `2` skipped, `0` failed**; job `3m 59s`, workflow `4m 4s`, M30.1 step `23s`; `M30_BUNDLE_SELF_TEST 9/9`, `M30_QUAL_SELF_TEST 6/6`, `M30_CHECKSUM 9 files zip_parity=True space_path=OK`, `M30_LAUNCHER 7/7`, `M30_BOOT1 PASS (sm_delta=48706 edit_delta=236)` (context menu, Clock, `Alt+F4`, `Alt+Tab`, `Win`/`Ctrl+Esc`, `Ctrl+Alt+Del`→`Esc`), `M30_BOOT2 PASS (22 files, 197/3828 clusters)`, `M30_ORACLE PASS (DOC.HTM=4915B:62410B5E, DOC.GZ=2086B:8964B03E, HDR.HEX=204B:E08EA347, NOTE.TXT=20B:0D0F3F7E, STATE.TXT=85B:A4545210)`, `M30_BOOT3_MISSING rc=35`, `M30_BOOT4_DIAG rc=33`, `VERIFY_QEMU_M30 PASS`, `HARNESS_SELF_TEST_M30 12/12`; `9` artifacts (`m20` `74.8 KB`, `m21` `116 KB`, `m23` `180 KB`, `m26` `177 KB`, `m28` `439 KB`, `m29` `7.64 KB`, `m30-qualification-artifacts` `458 KB`, `m30-release-bundle` `11.5 MB`, `qemu-guest-logs` `7.78 KB`).
> - **M30 (`v0.4.0` GUI flicker-fix candidate, `26a8cb7`):** [CI Run #93](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47656629110) ([job](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47656629110/job/146104446313)) — `31/2/0` (`3m 47s` job / `3m 51s` wf, `9` artifacts). Initial M30 candidate `ebf019b`: [CI Run #92](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47649768873) (`31/2/0`, `3m 46s` job / `3m 49s` wf).
> - **M29 (`v0.4.0-rc1`, `1a9725d`):** [CI Run #91](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47635646610) ([job](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47635646610/job/146038055725)) — `28/2/0` (`3m 35s` job / `3m 40s` wf, `15` PE32+ images / `648` imports, sentinel `64:978576E4`, `0` leaks, `7` artifacts).
> - **M28 (`v0.3.5-m28`, `4421aa4`):** [CI Run #87](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47623642065/job/146000082684) — `26/2/0` (`3m 5s` job / `3m 8s` wf, `fsck.fat` `77 files, 450/3828 clusters`).
> - **M27 (`v0.3.4-m27`, `eaffab9`):** [CI Run #84](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47594243951/job/145907414005) — `25/1/0` (`3m 53s` wf, `11/11` host `gcc` oracle parity).
> - **M26 (`v0.3.3-m26`, `37fbf62`):** [CI Run #79](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47577476149/job/145853999553) — `23/1/0` (`3m 50s` wf).
> - **M25 (`v0.3.2-m25`, `2c5e846`):** [CI Run #75](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47555551138/job/145784847620#step:41:1) — `21/1/0` (`2m 58s`).
> - **M24 (`v0.3.1-m24`, `dd49763`):** [CI Run #72](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47546778262/job/145757052359) — `20/1/0` (`3m 15s`).
> - **M23 (`v0.3.0-m23`, `f64f32d`):** [CI Run #71](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47539760515/job/145735136798) — `19/1/0` (`3m 13s`).
> - **M22 (`v0.2.39-m22`, `f1b8414`):** [CI Run #70](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47535333407).
> - **M1–M21 (`v0.2.38c`, `42b154e`, frozen i386 baseline):** [CI Run #69](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47526285424/job/145693444952) — `17/17` (`2m 57s`).
> - **M31 housekeeping (current tree, `VERSION=0.4.1`):** Offline `verify_m31_reuse_controls.py` (`8/8` self-test + repo check PASS), `make host-check` (`7/7` PASS), 64-bit ASan+UBSan `host_pe32test` & `host_ldrfuzz 20000` PASS, clean double-build `apex_krnl64.elf` bit-for-bit identical (`386,672 B`, SHA-256 `b6868ea5ad83678d352843d80ac2bcb02752bf343ed0d46f0fe7f04d65b153bc`), `apex_krnl.elf` (`303,056 B`, SHA-256 `6c22edd6b9058f74f843b0f78a0e0b31498a7830399cf5701ae90e2f97695f55`); **live CI verification (`M31-T02`, `M31-T06`) PENDING push**.

## Four-Tier Support Policy Summary

1. **Supported & tested:** **AMD64 (`x86_64`)** is the sole actively developed kernel (`Makefile`: `ARCH ?= amd64`), including the `331`-export PE32+ DLL subset (`KERNEL32`/`MSVCRT`/`USER32`/`GDI32`), desktop-launched **APEX DOC STUDIO** (`EXTM28.EXE`), interactive desktop polish (PS/2 modifiers/shortcuts, right-click context menu, live CMOS RTC Clock), pinned unmodified upstream utilities (`XXD.EXE`, `MINIGZIP.EXE`, `MD2HTML.EXE`), M1–M30.1 regression/hardening/bundle gates, and host 64-bit ASan+UBSan + `-m32` shared/PE32 tests.
2. **Deprecated & preserved separately:** The standalone **i386 (`x86-32`)** kernel is formally **deprecated**. Preserved verbatim at annotated tag **`i386-freeze-v0.2.38c`** (branch `i386-frozen`, commit `42b154e`, [CI Run #69](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47526285424/job/145693444952)) and verified live in the separate **archival** repository [`SEASONINREVERSES/apex-os-i386`](https://github.com/SEASONINREVERSES/apex-os-i386) (`M30-T03 PASS`, tag object `1f68fac86c64626eccdaf3713d798e5bfa44205f`, `68` ancestry commits). Under Option 2 (`docs/CI_POLICY.md`), `make ARCH=i386` remains on push/PR while automatic `qemu-system-i386` boots stay manual `workflow_dispatch` only. Zero i386 source files deleted.
3. **Planned in `0.5.0` work order (`M32`–`M42`):** Shared NT-oriented driver foundation, ReactOS proof port, software GDI/USER stack, writable `ext2`, runtime/loader contracts, networking/sockets, basic full-duplex audio, exercised Wine DLL integration (`>= 2` DLLs), qualified Windows-targeted Qt Widgets app, and graphical installer. Full 9-area M31.3 baseline inventory: `docs/INFRA_INVENTORY_M31.md`.
4. **Planned post-`0.5.0` / out of scope:** 32-bit x86 PE32 user-mode apps on AMD64 (`docs/PE32_ON_AMD64_COMPATIBILITY_PLAN.md`), 32-bit kernel drivers (`.sys`), Linux-driver translation shims, and hybrid-kernel experiments.

## 1. Architecture & Build Coverage

| Component | amd64 (Active Sole Target) | i386 (Deprecated / Frozen at `v0.2.38c`) | Verification |
| :--- | :--- | :--- | :--- |
| Multiboot v1 -> Protected (PAE) / Long Mode bootstrap | Verified | Verified on frozen tag (`PAE+NX`, `PAE-no-NX`, `no-PAE` halt); manual dispatch on `main` | `qemu-system-x86_64` on every push (Run #94); `qemu-system-i386` on tag/manual dispatch |
| Freestanding GCC + MinGW-w64 kernel & PE builds | Verified (`RELEASE` + `RELAY=1`) | Build-only smoke (`make ARCH=i386` Option 2) | CI Runs #69–#94 + M31 offline double-build |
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
| User-pointer `APEX_TRY` + `ProbeForRead`/`Write` boundary | Verified (Runs #91–#94) | Frozen | Standardized `ERROR_INVALID_PARAMETER (87)` for `NULL`/`""` vs `ERROR_NOACCESS (998)` for non-NULL unmapped/kernel VAs across 9 `KERNEL32` path wrappers + kernel syscalls |
| Ring 3 fault isolation (`#PF` -> `0xC0000005`) | Verified (Runs #91–#94) | Frozen | Faulting child terminated alone (`EXTM29L.EXE --fault`) with `0` leaked handles/GDI/pages |

## 3. PE Loader, CRT, Preemption, Sync, Storage, GUI & External Compatibility

| Capability | amd64 (Active Sole Target) | i386 / PE32 Status | Notes |
| :--- | :--- | :--- | :--- |
| Shared `lib/apex_ldr/ldr.c` bounds & overflow safety | Verified (64-bit ASan+UBSan) | **Active (`-m32` host, independent of i386 kernel)** | `host_ldrtest` + `host_ldrfuzz` (`20,000` ops each) |
| Raw PE32 loader `base/ntos/mm/pe.c` (`apex_pe.h`) | N/A (future `PE32_ON_AMD64`) | **Active (`host_pe32test` 64-bit ASan + `-m32`)** | Retained in Bucket **B3/B4** for future PE32-on-AMD64 |
| Runtime DLL loading (`LoadLibraryA`/`GetProcAddress`/`FreeLibrary`) | Verified (`[EXTM12_64]`, `[DEPS64]`) | Deprecated on i386 | Ring 3 `DllMain` outside kernel locks, atomic `LOADING`->`LOADED` commit/rollback |
| Timer-driven preemption & IRQL locking | Verified (`[PREEMPT64]`, uniprocessor) | Cooperative (frozen) | PIT IRQ0 (`200 Hz`), `FXSAVE`/`FXRSTOR`, per-thread `TEB64` `IA32_GS_BASE` |
| Unmodified third-party CLI utilities (`XXD`, `MINIGZIP`, `MD2HTML`) | Verified (Runs #69–#94) | Deprecated on i386 | Zero source patches; `11/11` native host `gcc` byte-for-byte oracle parity |
| Preemptive heap & dynamic-loader concurrency (`EXTM17.EXE`) | Verified (Runs #69–#94) | Deprecated on i386 | `CRITICAL_SECTION` + Process Heap locks |
| Dual-CR3 child processes, blocking sync & stdio pipes (`EXTM19`, `EXTM24`) | Verified (Runs #65–#94) | Deprecated on i386 | `32`-slot Event/Mutex/Semaphore, `sti; hlt; cli` idle halt, deadlock detection, `2,048 B` `stdin`/`stdout`/`stderr` pipes |
| Full-volume strict-8.3 writable FAT32 (`EXTM18`, `EXTM25`) | Verified (Runs #65–#94) | Read-only (frozen) | Subdirs depth `<= 8`, dual `FAT1`/`FAT2` rollback, FSInfo sync, rename/move, CWD, `fsck.fat 4.2` clean |
| External Ring 3 bitmap GUI, input routing & controls (`EXTM20`, `EXTM21`, `EXTM23`, `EXTM26`) | Verified (Runs #66–#94) | Kernel shell only (frozen) | Shadow SSDT64 `32` DCs, `16` DIBs, `16` `HRGN`s, pure Ring 3 `BUTTON`/`EDIT`/`LISTBOX`/`STATIC`, zero `KeUserModeCallback` |
| Desktop-launched external app workflow (`EXTM28.EXE` — **APEX DOC STUDIO**) | Verified (Runs #87–#94) | Returns `STATUS_NOT_SUPPORTED` | Integrated desktop acceptance: `12` QMP PPMs, `5/5` host `gcc` oracle match, cold-boot reopen, `0` leaks |
| Negative-path & lifecycle hardening (`EXTM29.EXE` + `EXTM29L.EXE`) | **Verified (Runs #91–#94)** | Deprecated on i386 | `6` missing file/exe, `6` utility negative args/malformed inputs, `4` pipe checks, `24` invalid handle/pointer/W^X/unsupported checks, leak-on-exit (`rc=7`) & faulting child (`0xC0000005`), `5x` lifecycle cycles, sentinel `978576E4` |
| Interactive Desktop Polish (`v0.4.1`, M30.1) & 4-boot exact-media bundle | **Verified ([Run #94](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47659446191), `8853b08`)** | Build-only smoke (`apps/clock_app.c`) | Double-buffered compositor, PS/2 modifiers/shortcuts (`Win`/`Ctrl+Esc`, `Alt+Tab`, `Alt+F4`, `Ctrl+Alt+Del`, `Shift+F10`/`Menu`), 6-item right-click context menu, CMOS RTC Clock app + clickable UTC chip, `11.5 MB` VM bundle |

## 4. M31.3 NT Driver Infrastructure Baseline Summary

See `docs/INFRA_INVENTORY_M31.md` for full line references and test evidence:

- **Partial (6 areas):** Driver loading, Objects and references, Dispatch and completion, User-buffer handling, Interrupts and deferred work, Shutdown and cleanup.
- **Insufficiently tested (1 area):** Locking and execution contexts (UP IRQ-mask only; `ExAllocatePoolWithTag` unguarded against IRQ/concurrent calls).
- **Absent (2 areas):** Device discovery and resources (PCI bus/BAR/`CM_RESOURCE_LIST`/PnP/ACPI), DMA and device mappings (`MmMapIoSpace`/`IoGetDmaAdapter`/scatter-gather).

## 5. Exported Compatibility Surface & Negative Self-Tests (`M31` / `0.4.1`)

- **PE32+ DLL exports (`331` total unique exports — unchanged across M27–M31):** `KERNEL32.DLL` (`108`), `MSVCRT.DLL` (`159`; `CRT_HEAP_ARENA_SZ` `2 MiB`), `USER32.DLL` (`42`; no cross-import on `GDI32.DLL`), `GDI32.DLL` (`22`; strictly `2` PE sections `.text` + `.edata`).
- **Declarative `.spec` stub exports (`host_specgen`):** `116` stubs (`ntdll.dll`: `18`, `user32.dll`: `26`, `kernel32.dll`: `28`, `gdi32.dll`: `16`, `advapi32.dll`: `11`, `ws2_32.dll`: `17`).
- **Static import audit (`tools/check_pe64_imports.py`):** **`15` PE32+ images** (`648` imports resolved cleanly).
- **Built-in kernel-linked apps (`apps/*.c`):** `15` entrypoints across `8` files (incl. `AppRunClockApp`, `AppRunSecurityDialog` in `apps/clock_app.c`).
- **Negative mutation self-tests (`226/226` total; `217/217` automatic on `main` + `9/9` i386 manual dispatch):** Previous `211/211` auto (M1–M36, M36 CI-verified at `6167ae8` `37/2/0`) + **`6/6` M37 full-duplex audio verifier** (`tools/verify_qemu_log.sh --m37-self-test`) + `4/4` i386 PAE+NX + `5/5` i386 CPU fallback.
- **Explicit Boot-Banner Note:** Immutable frozen tag `i386-freeze-v0.2.38c` (`42b154e`) preserves historical `Auberon-OS v0.2.33` banner verbatim; `main` displays `Apex OS v0.4.1 (amd64 Graphical Server)` and `Apex OS v0.4.1 (Deprecated i386 Baseline Build)`.

| exFAT Volume Support (M40) — **Experimental** | `drivers/fs/exfat.c`, `public/include/apex_exfat.h`, `drivers/fs/m40_selftest.c` | **Experimental** (not stable). Original MIT C11; `EXFAT_LICENSE_GATE_RESOLVED=1U` (licensing gate marked resolved by owner JW `2026-12-12`). Implemented & tested in host/CI + in-RAM kernel self-test (`M40-T01`–`T12`, `mkfs.exfat`/`fsck.exfat -n`): format, clean RW & explicit RO mounts, UTF-16LE BMP upcase case-insensitive lookup, CRUD, `NoFatChain`->FAT transition, `>4 GiB` sparse host write/read (`5 GiB` fixture), `VolumeDirty` RW refusal, optional non-boot installer target (`ext2` remains default). No POSIX perms/ACLs/symlinks/journaling/crash safety; **not** part of Task D's approved FAT32/ext2 independent boot chain. |
| Installation Engine & Independent Boot (M41) | `base/setup/install_engine.c`, `base/setup/installer_logo.c`, `public/include/apex_install.h` | Original MIT C11 (`M41-T01`–`T10`; CI Run #111 `63faa49` `42/2/0`, `29/29` host + `e2fsck` + `fsck.exfat`) |
| Graphical Installer & Integrated Acceptance (M42) | `base/setup/gui_installer.c`, `base/setup/m42_selftest.c`, `public/include/apex_gui_installer.h` | Original MIT C11 (`M42-T01`–`T08`; CI Run #114 `658dfbb` `4m 36s`, `53/53` host/ASan/UBSan + QEMU) |
| Hardening, Provenance & Exact-Media Release Audit (M43) | `tools/verify_m43_release_audit.py`, `.github/workflows/release-candidate.yml` | Original MIT Python (`M43-T01`–`T10`; ELF `<0x800000` gate, exFAT RO gate check, `0` `KeUserModeCallback`, RC double-build fix) |
