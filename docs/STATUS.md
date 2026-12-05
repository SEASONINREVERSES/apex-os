# Apex OS Component Maturity Matrix (`v0.3.1-m24`)

This document summarizes the verified build, host-test, and QEMU guest-runtime status of **Apex OS** as of **`v0.3.1-m24`**.

> **CI Evidence & Verification Boundary:**
> - **M23 (`v0.3.0-m23`, commit `f64f32d`):** [CI Run #71](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47539760515/job/145735136798) verified green on first run (`19` passed, `1` skipped optional manual-dispatch freeze-tag check, `0` failed; workflow `3m 13s`, job `3m 9s`; full step list and M23 log inspected).
> - **M22 (`v0.2.39-m22`, commit `f1b8414`):** [CI Run #70](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47535333407) succeeded (public CI result and artifact listings confirmed; sign-in-protected log output was not directly inspected).
> - **M1–M21 (`v0.2.38c`, commit `42b154e`, frozen i386 baseline):** [CI Run #69](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47526285424/job/145693444952) verified green with full log inspection (`17/17` steps in `2m 57s`).
> - **M24 (`v0.3.1-m24`, current working tree):** Locally built and verified (AMD64 kernel, host suite, `KERNEL32.DLL` `94` exports, `MSVCRT.DLL` `138` exports, stack-usage & export audits, i386 `-m32` spot checks, synthetic log/PPM self-tests); **live QEMU/MinGW-w64 CI run pending push**.

## Support Policy Summary

- **Primary architecture:** **AMD64 (`x86_64`)** is the default build target (`Makefile`: `ARCH ?= amd64`) and the primary target for all new features and release acceptance.
- **Frozen i386 baseline:** The **i386 (`x86-32`)** kernel is frozen at tag **`i386-freeze-v0.2.38c`** (branch `i386-frozen`, commit `42b154e`, verified green in [CI Run #69](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47526285424/job/145693444952)). New features and AMD64 parity are **not** promised on i386; current `main` may diverge. See `docs/I386_FREEZE_BASELINE.md`.
- **32-bit applications on AMD64 (WOW64):** Deferred / undecided as a separate future architectural decision.
- **i386 fix-acceptance policy:** On `i386-frozen`, only verified security fixes, upstream toolchain reproduction fixes, and baseline-documentation corrections are accepted. Zero i386 source files have been deleted (`docs/I386_SHARED_CODE_AUDIT.md`).
- **CI policy:** AMD64 release-critical checks remain strictly required. Temporary i386 build/boot smoke checks remain active on `main` and will be reassessed at the **Milestone 28** checkpoint (`docs/CI_POLICY.md`).

## 1. Architecture & Build Coverage

| Component | amd64 (Primary) | i386 (Frozen at `v0.2.38c`) | Verification |
| :--- | :--- | :--- | :--- |
| Multiboot v1 -> Protected (PAE) / Long Mode bootstrap | Verified | Verified (PAE+NX, PAE-no-NX, no-PAE halt) | `qemu-system-x86_64`, `qemu-system-i386` in CI |
| Freestanding GCC + MinGW-w64 kernel & PE builds | Verified (`RELEASE` + `RELAY=1`) | Verified (GCC `ARCH=i386`) | CI Runs #69, #70, #71 |
| FAT32 disk image & Registry Hive (`SYSTEM.HIV`) | Verified | Verified (`7` keys, `20` values, `1,452 B`) | `tools/mkdisk.py`, `host_mkhive --verify`, guest mount |
| TJF journaled FS (USA fixup, torn-write, ARIES WAL) | Verified (`3/3`) | Verified (`3/3`) | `host_tjfutil` + guest `[TJF]` PASS on both arches |
| Security Reference Monitor (DACL/SACL/Deny precedence) | Verified (`4/4`) | Verified (`4/4`) | Guest `[SE]` PASS on both arches |
| COM `IUnknown` vtable ABI self-test | N/A | Verified (`3/3`) | Guest `[COM]` PASS on `i386` |

## 2. Memory Management & Protection

| Capability | amd64 (Primary) | i386 (Frozen at `v0.2.38c`) | Notes |
| :--- | :--- | :--- | :--- |
| Strict W^X image loading (RW -> final section perms) | Verified | Verified | RWX sections, direct RWX allocations, and pairwise page-rounded overlaps rejected |
| Hardware NX enforcement | Verified (`EFER.NXE`, bit 63) | Verified (3-level PAE `CR4.PAE=1`, `EFER.NXE=1`, bit 63) | `docs/I386_MEMORY_PROTECTION_POLICY.md`; CI verifies `pentium3,+nx`, `pentium3` fallback, and `pentium` no-PAE halt |
| Dynamic `VirtualAlloc`/`VirtualFree`/`VirtualProtect` & Process Heap | Verified (`[EXTM12_64]`) | Frozen (not planned) | 64 KiB user VA allocation, atomic `Mm64ProtectUserRegion`, `GetProcessHeap`/`HeapCreate`/`HeapAlloc`/`HeapReAlloc`/`HeapFree` |
| Mid-process failure rollback & PT reclamation | Verified (`[ROLLBACK64]`, `[ADV64]`) | Partial (VAD/frame free) | `amd64` sweeps alloc (`0..15`), map (`0..5`), and protect (`0..2`) across 2 MiB PD boundary with `0` leaked frames |
| Ring 3 `RW+NX -> RX` transition & fault verification | Verified (`[WXTRANS64]`) | Verified (`[MM32]`) | Both architectures prove live Ring 3 RX execution, NX execution `#PF`, and RO write `#PF` |

## 3. PE Loader, CRT, Preemption, Sync, Storage, GUI & External Compatibility

| Capability | amd64 (Primary) | i386 (Frozen at `v0.2.38c`) | Notes |
| :--- | :--- | :--- | :--- |
| Shared `lib/apex_ldr/ldr.c` bounds & overflow safety | Verified (64-bit ASan+UBSan) | Verified (`-m32`) | `host_ldrtest` + `host_ldrfuzz` (`20,000` ops each) |
| Runtime DLL loading (`LoadLibraryA`/`GetProcAddress`/`FreeLibrary`) | Verified (`[EXTM12_64]`, `[DEPS64]`) | Frozen (not planned) | Ring 3 `DllMain` outside kernel locks, `LOADING` -> `LOADED` commit or atomic rollback (`docs/DYNAMIC_MEMORY_AND_LOADER_POLICY.md`) |
| Timer-driven preemption & IRQL locking | Verified (`[PREEMPT64]`, uniprocessor) | Cooperative (frozen) | PIT IRQ0 (`100 Hz` early boot / `200 Hz` preemptive & GUI) preserving GPRs, `FXSAVE`/`FXRSTOR`, and per-thread `TEB64` `IA32_GS_BASE` (`docs/PREEMPTION_AND_SYNCHRONIZATION_POLICY.md`) |
| Read-only FAT32 File Input & CRT-linked target (`EXTCKSUM.EXE`) | Verified (`[EXTM13_64]`) | Frozen (not planned) | Verifies `\APEX\M13FIX.TXT` (`64 B`, `CRC32=0xF1DB3B08`, short-read, EOF, `ERROR_FILE_NOT_FOUND=2`) |
| Unmodified third-party console utility (`XXD.EXE`) | Verified (`[EXTM16_64]`, Run #71) | Frozen (not planned) | Unmodified pinned `vim/src/xxd/xxd.c` (`v9.1.1616`, SHA-256 verified), exact match against `apps/ext_compat/m16_expected.txt` (`204 B`, `SHA-256=d3cf6bee...81a47`) |
| Preemptive heap & dynamic-loader concurrency (`EXTM17.EXE`) | Verified (`[EXTM17_64]`, uniprocessor) | Frozen (not planned) | Thread-safe `CRITICAL_SECTION` + Process Heap locks, `LOADING`/`UNLOADING` loader rules (`docs/CONCURRENCY_AND_LOADER_LIFETIME_POLICY.md`) |
| Writable FAT32 application files (`EXTM18.EXE`) | Verified (`[EXTM18_64]`, `fsck.fat`, `mcopy`, Boot 2 persist) | Read-only (frozen) | Bounded `\APEX\<8.3>` create/multi-cluster write/overwrite/0B/error/injected-fail (`docs/WRITABLE_FAT32_POLICY.md`) |
| Dual-CR3 child processes & redirected stdout (`EXTM19.EXE` + `EXTM19C.EXE`) | Verified ([Run #65](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47500966843/job/145614665691), Runs #69–#71) | Frozen (not planned) | Isolated 4-level PML4 `CR3`, `2,048 B` kernel anonymous pipes, `CreatePipe`/`CreateProcessA`/`GetExitCodeProcess`, `0` leaked frames (`docs/PROCESS_AND_PIPE_POLICY.md`) |
| External Ring 3 GUI application (`EXTM20.EXE`) | Verified ([Run #66](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47520193394/job/145674612021), Runs #69–#71) | Kernel shell only (frozen) | Pure Ring 3 `USER32.DLL` + `GDI32.DLL`, serial-synced QMP `screendump` (`tools/run_m20_qmp.py`, `docs/GUI_AND_QMP_POLICY.md`) |
| Integrated application workflow (`EXTM21.EXE` + `XXD.EXE`, M22 hardened) | Verified ([Run #69](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47526285424/job/145693444952), [Run #70](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47535333407), [Run #71](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47539760515/job/145735136798)) | Frozen (not planned) | `3x` repeated fresh-disk runs, forced worker/child overlap (`overlap>=4`), explicit `PIPE_BUFSZ` + `blk_wr>0`, `frame0` bit-exact `480,000 px` teardown, `8/8` PPM + `8/8` log self-tests (`docs/INTEGRATED_WORKFLOW_POLICY.md`) |
| Interactive external GUI input & window routing (`EXTM23.EXE`) | **Verified** ([Run #71](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47539760515/job/145735136798), `f64f32d`, `3s`) | Frozen (not planned) | `focus_switches=3`, `keys=a:1/b:2`, `lbtn=a:2/b:2`, `rbtn=a:1/b:0`, `stale_purged=1`, `stale_err=1400`, `moves=24`, teardown `479,736` exact px (`cursor_delta=44`), `0` leaks, `7` screendumps, `8/8` PPM + `7/7` log self-tests (`docs/GUI_INPUT_ROUTING_POLICY.md`) |
| Blocking sync & complete `stdin`/`stdout`/`stderr` redirection (`EXTM24.EXE` + `EXTM24C.EXE` + `XXD.EXE` stdin) | **Implemented in `v0.3.1-m24` (pending live CI run)** | Frozen (not planned) | `32` bounded sync objects (Event/Mutex/Semaphore), atomic `WaitForMultipleObjects` (`1..8` handles), `WAIT_ABANDONED_0`, `sti; hlt; cli` idle halt, `Rip -= 2` pipe restart, `ERROR_POSSIBLE_DEADLOCK=1131`, split `MSVCRT` `stderr` + buffered `stdin` pipe reading, `2x` `6,144 B` simultaneous stream, unmodified `XXD.EXE` stdin oracle, `8/8` M24 log self-tests (`docs/SYNC_AND_CONSOLE_REDIR_POLICY.md`) |

## 4. Exported Compatibility Surface & Negative Self-Tests

- **PE32+ DLL exports (`Makefile` `mkpe64_dll.py`, `275` total unique exports):** `KERNEL32.DLL` (`94`, `+8` in M24: `WaitForMultipleObjects`, `CreateEventA`, `SetEvent`, `ResetEvent`, `CreateMutexA`, `ReleaseMutex`, `CreateSemaphoreA`, `ReleaseSemaphore`), `MSVCRT.DLL` (`138`), `USER32.DLL` (`31`), `GDI32.DLL` (`12`).
- **Declarative `.spec` stub exports (`host_specgen`):** `116` stubs (`ntdll.dll`: `18`, `user32.dll`: `26`, `kernel32.dll`: `28`, `gdi32.dll`: `16`, `advapi32.dll`: `11`, `ws2_32.dll`: `17`).
- **Built-in kernel-linked apps (`apps/*.c`):** `13` entrypoints across `7` files.
- **Negative mutation self-tests (`77/77` total in `v0.3.1-m24`):** `18/18` amd64 boot log, `5/5` M20 log, `6/6` M20 PPM, `8/8` M21 log, `8/8` M21 PPM, `7/7` M23 log, `8/8` M23 PPM, `8/8` M24 log, `4/4` i386 PAE+NX log, `5/5` i386 CPU fallback log.
- **Current AMD64 Limitations (Targeted by M25–M29 or Deferred):**
  - Uniprocessor only (no SMP/APIC/TLB shootdown — deferred beyond `v0.4.0`).
  - Named sync objects, named pipes, and overlapped I/O remain out of scope (return `ERROR_NOT_SUPPORTED`).
  - FAT32 writes bounded to `\APEX\<8.3>` without subdirectories, delete, or rename pending **M25 (`v0.3.2`)** (LFN & AHCI/DMA remain deferred).
  - Ring 3 GUI bounded to `16` windows, `32` solid brushes, and `16` DCs without DIB/bitmap surfaces or reusable controls pending **M26 (`v0.3.3`)** (zero `KeUserModeCallback`).
  - Only `1` unmodified upstream utility (`XXD.EXE`) verified so far; additional pinned upstream utilities targeted in **M27 (`v0.3.4`)**.
  - Desktop shell launcher for external Ring 3 `.EXE` workflows targeted in **M28 (`v0.3.5`)**.
  - Immutable frozen tag `i386-freeze-v0.2.38c` (`42b154e`) preserves historical `Auberon-OS v0.2.33` boot banner verbatim; `main` displays `Apex OS v0.3.1`.
