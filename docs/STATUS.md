# Auberon-OS Component Maturity Matrix (`v0.2.39-m22`)

This document summarizes the verified build, host-test, and QEMU guest-runtime status of **Auberon-OS** (formerly Project Monolith: Apex) as of **`v0.2.39-m22`**.

## Support Policy Summary

- **Primary architecture:** **AMD64 (`x86_64`)** is the default build target (`Makefile`: `ARCH ?= amd64`) and the primary target for all new features and release acceptance.
- **Frozen i386 baseline:** The **i386 (`x86-32`)** kernel is frozen at tag **`i386-freeze-v0.2.38c`** (branch `i386-frozen`, commit `42b154e`, verified green in [CI Run #69](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47526285424/job/145693444952)). New features and AMD64 parity are **not** promised on i386; current `main` may diverge from the frozen snapshot. See `docs/I386_FREEZE_BASELINE.md`.
- **32-bit applications on AMD64 (WOW64):** Deferred / undecided as a separate future architectural decision.
- **i386 fix-acceptance policy:** On `i386-frozen`, only verified security fixes, upstream toolchain reproduction fixes, and baseline-documentation corrections are accepted. Zero i386 source files were deleted during the Milestone 22 freeze (`docs/I386_SHARED_CODE_AUDIT.md`).
- **CI policy:** AMD64 release-critical checks remain strictly required. Temporary i386 build/boot smoke checks remain active on `main` and will be reassessed after 3–5 AMD64 milestones (`docs/CI_POLICY.md`).

## 1. Architecture & Build Coverage

| Component | amd64 (Primary) | i386 (Frozen at `v0.2.38c`) | Verification |
| :--- | :--- | :--- | :--- |
| Multiboot v1 -> Protected (PAE) / Long Mode bootstrap | Verified | Verified (PAE+NX, PAE-no-NX, no-PAE halt) | `qemu-system-x86_64`, `qemu-system-i386` in CI |
| Freestanding GCC + MinGW-w64 kernel & PE builds | Verified (`RELEASE` + `RELAY=1`) | Verified (GCC `ARCH=i386`) | CI Steps 5–7 |
| FAT32 disk image & Registry Hive (`SYSTEM.HIV`) | Verified | Verified (`7` keys, `20` values, `1,452 B`) | `tools/mkdisk.py`, `host_mkhive --verify`, guest mount |
| TJF journaled FS (USA fixup, torn-write, ARIES WAL) | Verified (`3/3`) | Verified (`3/3`) | `host_tjfutil` + guest `[TJF]` PASS on both arches |
| Security Reference Monitor (DACL/SACL/Deny precedence) | Verified (`4/4`) | Verified (`4/4`) | Guest `[SE]` PASS on both arches |
| COM `IUnknown` vtable ABI self-test | N/A | Verified (`3/3`) | Guest `[COM]` PASS on `i386` |

## 2. Memory Management & Protection

| Capability | amd64 (Primary) | i386 (Frozen at `v0.2.38c`) | Notes |
| :--- | :--- | :--- | :--- |
| Strict W^X image loading (RW -> final section perms) | Verified | Verified | RWX sections, direct RWX allocations, and pairwise page-rounded overlaps rejected |
| Hardware NX enforcement | Verified (`EFER.NXE`, bit 63) | Verified (3-level PAE `CR4.PAE=1`, `EFER.NXE=1`, bit 63) | `docs/I386_MEMORY_PROTECTION_POLICY.md`; CI verifies `pentium3,+nx` (NX `#PF Err=0x15`, RO write `#PF Err=0x07`), `pentium3` (PAE-no-NX fallback), and `pentium` (no-PAE halt) |
| Dynamic `VirtualAlloc`/`VirtualFree`/`VirtualProtect` & Process Heap | Verified (`[EXTM12_64]`) | Frozen (not planned) | 64 KiB user VA allocation, atomic `Mm64ProtectUserRegion`, `GetProcessHeap`/`HeapCreate`/`HeapAlloc`/`HeapReAlloc`/`HeapFree` |
| Mid-process failure rollback & PT reclamation | Verified (`[ROLLBACK64]`, `[ADV64]`) | Partial (VAD/frame free) | `amd64` sweeps alloc (`0..15`), map (`0..5`), and protect (`0..2`) across 2 MiB PD boundary with `0` leaked frames |
| Ring 3 `RW+NX -> RX` transition & fault verification | Verified (`[WXTRANS64]`) | Verified (`[MM32]`) | Both architectures prove live Ring 3 RX execution, NX execution `#PF`, and RO write `#PF` |

## 3. PE Loader, CRT, Preemption, Storage, GUI & External Compatibility

| Capability | amd64 (Primary) | i386 (Frozen at `v0.2.38c`) | Notes |
| :--- | :--- | :--- | :--- |
| Shared `lib/apex_ldr/ldr.c` bounds & overflow safety | Verified (64-bit ASan+UBSan) | Verified (`-m32`) | `host_ldrtest` + `host_ldrfuzz` (`20,000` ops each) |
| Runtime DLL loading (`LoadLibraryA`/`GetProcAddress`/`FreeLibrary`) | Verified (`[EXTM12_64]`, `[DEPS64]`) | Frozen (not planned) | Ring 3 `DllMain` outside kernel locks, `LOADING` -> `LOADED` commit or atomic rollback (`docs/DYNAMIC_MEMORY_AND_LOADER_POLICY.md`) |
| Timer-driven preemption & IRQL locking | Verified (`[PREEMPT64]`, uniprocessor) | Cooperative (frozen) | PIT IRQ0 (`200 Hz`) Ring 3 preemption preserving GPRs, `FXSAVE`/`FXRSTOR` SSE2/x87, and per-thread `TEB64` `IA32_GS_BASE` (`docs/PREEMPTION_AND_SYNCHRONIZATION_POLICY.md`) |
| Read-only FAT32 File Input & CRT-linked target (`EXTCKSUM.EXE`) | Verified (`[EXTM13_64]`) | Frozen (not planned) | Verifies `\APEX\M13FIX.TXT` (`64 B`, `CRC32=0x6F794936`, short-read, EOF, `ERROR_FILE_NOT_FOUND=2`) |
| Unmodified third-party console utility (`XXD.EXE`) | Verified (`[EXTM16_64]`) | Frozen (not planned) | Unmodified pinned `vim/src/xxd/xxd.c` (`v9.1.1616`, SHA-256 verified), exact match against `apps/ext_compat/m16_expected.txt` (`docs/THIRD_PARTY_UTILITY_COMPAT.md`) |
| Preemptive heap & dynamic-loader concurrency (`EXTM17.EXE`) | Verified (`[EXTM17_64]`, uniprocessor) | Frozen (not planned) | Thread-safe `CRITICAL_SECTION` + Process Heap locks, `LOADING`/`UNLOADING` loader rules (`docs/CONCURRENCY_AND_LOADER_LIFETIME_POLICY.md`) |
| Writable FAT32 application files (`EXTM18.EXE`) | Verified (`[EXTM18_64]`, `fsck.fat`, `mcopy`, Boot 2 persist) | Read-only (frozen) | Bounded `\APEX\<8.3>` create/multi-cluster write/overwrite/0B/error/injected-fail (`docs/WRITABLE_FAT32_POLICY.md`) |
| Dual-CR3 child processes & redirected stdout (`EXTM19.EXE` + `EXTM19C.EXE`) | Verified ([Run #65](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47500966843/job/145614665691) `a4f2627` & Run #69) | Frozen (not planned) | Isolated 4-level PML4 `CR3`, `2,048 B` kernel anonymous pipes, `CreatePipe`/`CreateProcessA`/`GetExitCodeProcess`, `0` leaked frames (`docs/PROCESS_AND_PIPE_POLICY.md`) |
| External Ring 3 GUI application (`EXTM20.EXE`) | Verified ([Run #66](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47520193394/job/145674612021) `1bd3c0f` & Run #69) | Kernel shell only (frozen) | Pure Ring 3 `USER32.DLL` (`27` exports) + `GDI32.DLL` (`12` exports), serial-synced QMP `screendump` (`tools/run_m20_qmp.py`, `docs/GUI_AND_QMP_POLICY.md`) |
| Integrated application workflow (`EXTM21.EXE` + `XXD.EXE`) | **Verified** ([Run #69](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47526285424/job/145693444952) `v0.2.38c`, `42b154e`: `17/17` steps in `2m 57s`, Step 12 `6s`, `xcr3_delta=40`, `blk_wr=27`, `pfn=114->114`, `0` leaks); **hardened in `v0.2.39-m22` (pending M22 CI run)** | Frozen (not planned) | M22 adds forced worker/child overlap (`overlap>=4`), explicit `APEX64_PROC_INFO_PIPE_BUFSZ` + `blk_wr>0` per-run assertions, `m21_frame0_desktop.ppm` bit-exact `480,000 px` teardown verification, `3x` repeated fresh-disk CI runs, and `8/8` PPM + `8/8` log negative self-tests (`docs/INTEGRATED_WORKFLOW_POLICY.md`) |

## 4. Exported Compatibility Surface & Negative Self-Tests

- **PE32+ DLL exports (`Makefile` `mkpe64_dll.py`, `263` total unique exports):** `KERNEL32.DLL` (`86`), `MSVCRT.DLL` (`138`), `USER32.DLL` (`27`), `GDI32.DLL` (`12`).
- **Declarative `.spec` stub exports (`host_specgen`):** `112` i386 stubs (`ntdll.dll`: `14`, `user32.dll`: `26`, `kernel32.dll`: `28`, `gdi32.dll`: `16`, `advapi32.dll`: `11`, `ws2_32.dll`: `17`).
- **Built-in kernel-linked apps (`apps/*.c`):** `13` entrypoints across `7` files.
- **Negative mutation self-tests (`54/54` total in `v0.2.39-m22`):** `18/18` amd64 boot log, `5/5` M20 log, `6/6` M20 PPM, `8/8` M21 log, `8/8` M21 PPM, `4/4` i386 PAE+NX log, `5/5` i386 CPU fallback log.
- **Current AMD64 Limitations:** Uniprocessor only (no SMP/APIC/TLB shootdown); Ring 0 interrupts defer rescheduling until user-mode return; FAT32 writes bounded to `\APEX\<8.3>` without LFN/rename/delete/journaling; anonymous pipes fixed at `2,048 B` without named pipes, overlapped I/O, or stdin redirection; Ring 3 GUI bounded to `16` windows, `32` solid brushes, and `16` DCs without DIB sections, mouse-click routing, or `KeUserModeCallback`; `base/ntos/init/main.c:42` prints `v0.2.33` on the frozen i386 commit.
