# Auberon-OS Component Maturity Matrix (v0.2.37)

This document summarizes the verified build, host-test, and QEMU guest-runtime status of **Auberon-OS** (formerly Project Monolith: Apex) across `amd64` and `i386` as of **v0.2.37** (Milestones 1–19 verified green in CI at `v0.2.36` Run #65; Milestone 20 implemented for headless QMP CI verification).

## 1. Architecture & Build Coverage

| Component | amd64 | i386 | Verification |
| :--- | :--- | :--- | :--- |
| Multiboot v1 -> Protected (PAE) / Long Mode bootstrap | Verified | Verified (PAE+NX, PAE-no-NX, no-PAE halt) | `qemu-system-x86_64`, `qemu-system-i386` in CI |
| Freestanding GCC + MinGW-w64 kernel & PE builds | Verified (`RELEASE` + `RELAY=1`) | Verified | CI Steps 5–7 |
| FAT32 disk image & Registry Hive (`SYSTEM.HIV`) | Verified | Verified | `tools/mkdisk.py`, `host_mkhive --verify`, guest mount |
| TJF journaled FS (USA fixup, torn-write, ARIES WAL) | Verified | Verified | `host_tjfutil` + guest `[TJF]` PASS on both arches |
| Security Reference Monitor (DACL/SACL/Deny precedence) | Verified | Verified | Guest `[SE]` PASS on both arches |
| COM `IUnknown` vtable ABI self-test | N/A | Verified | Guest `[COM]` PASS on `i386` |

## 2. Memory Management & Protection

| Capability | amd64 | i386 | Notes |
| :--- | :--- | :--- | :--- |
| Strict W^X image loading (RW -> final section perms) | Verified | Verified | RWX sections, direct RWX allocations, and pairwise page-rounded overlaps rejected |
| Hardware NX enforcement | Verified (`EFER.NXE`, bit 63) | Verified (3-level PAE `CR4.PAE=1`, `EFER.NXE=1`, bit 63) | Documented in `docs/I386_MEMORY_PROTECTION_POLICY.md`; CI verifies `pentium3,+nx` (RX exec OK, NX `#PF Err=0x15`, RO write `#PF Err=0x07`), `pentium3` (PAE-without-NX fallback), and `pentium` (no-PAE clean halt) |
| Dynamic `VirtualAlloc`/`VirtualFree`/`VirtualProtect` & Process Heap | Verified (`[EXTM12_64]`) | Not yet implemented | 64 KiB user VA allocation, atomic `Mm64ProtectUserRegion`, `GetProcessHeap`/`HeapCreate`/`HeapAlloc`/`HeapReAlloc`/`HeapFree` |
| Mid-process failure rollback & PT reclamation | Verified (`[ROLLBACK64]`, `[ADV64]`) | Partial (VAD/frame free) | `amd64` sweeps alloc (`0..15`), map (`0..5`), and protect (`0..2`) across 2 MiB PD boundary with 0 leaked frames |
| Ring 3 `RW+NX -> RX` transition & fault verification | Verified (`[WXTRANS64]`) | Verified (`[MM32]`) | Both architectures prove live Ring 3 RX execution, NX execution `#PF`, and RO write `#PF` |

## 3. PE Loader, CRT, Preemption, Storage, GUI & External Compatibility

| Capability | amd64 | i386 | Notes |
| :--- | :--- | :--- | :--- |
| Shared `lib/apex_ldr/ldr.c` bounds & overflow safety | Verified (64-bit ASan+UBSan) | Verified (`-m32`) | `host_ldrtest` + `host_ldrfuzz` (20,000 per-op invariant checks) |
| Runtime DLL loading (`LoadLibraryA`/`GetProcAddress`/`FreeLibrary`) | Verified (`[EXTM12_64]`, `[DEPS64]`) | Not yet implemented | Ring 3 `DllMain` outside kernel locks, `LOADING` -> `LOADED` commit or atomic rollback (`docs/DYNAMIC_MEMORY_AND_LOADER_POLICY.md`) |
| Timer-driven preemption & IRQL locking | Verified (`[PREEMPT64]`, uniprocessor) | Cooperative | PIT IRQ0 (`200 Hz`) Ring 3 preemption preserving GPRs, 512-byte `FXSAVE`/`FXRSTOR` SSE2/x87, and per-thread `TEB64` `IA32_GS_BASE`; IRQL interrupt-save spinlocks (`docs/PREEMPTION_AND_SYNCHRONIZATION_POLICY.md`) |
| Read-only FAT32 File Input & CRT-linked target (`EXTCKSUM.EXE`) | Verified (`[EXTM13_64]`) | Not yet implemented | `CreateFileA`/`ReadFile`/`WriteFile`/`CloseHandle`/`GetCommandLineA`; verifies `\APEX\M13FIX.TXT` (`64B`, `CRC32=0x6F794936`, short-read, EOF, missing-file `ERROR_FILE_NOT_FOUND=2`) |
| Unmodified third-party console utility (`XXD.EXE`) | Verified (`[EXTM16_64]`) | Not yet implemented | Unmodified pinned `vim/src/xxd/xxd.c` (`v9.1.1616`, SHA-256 verified) compiled with `x86_64-w64-mingw32-gcc -O2 -DWIN32`, byte-for-byte output matched against `apps/ext_compat/m16_expected.txt` (`docs/THIRD_PARTY_UTILITY_COMPAT.md`) |
| Preemptive heap & dynamic-loader concurrency (`EXTM17.EXE`) | Verified (`[EXTM17_64]`, uniprocessor) | Not yet implemented | Thread-safe `CRITICAL_SECTION` + Process Heap locks, `LOADING`/`UNLOADING` loader lifetime rules, per-transaction `DllMain` rollback, coordinated 2-thread Ring 3 rendezvous tests (`docs/CONCURRENCY_AND_LOADER_LIFETIME_POLICY.md`) |
| Writable FAT32 application files (`EXTM18.EXE`) | Verified (CI Run #64 `v0.2.35h` & Run #65 `v0.2.36`: `[EXTM18_64]`, `fsck.fat`, `mcopy`, Boot 2 persist) | Read-only | Bounded `\APEX\<8.3>` create/multi-cluster write/overwrite/0B/error/injected-fail + rootless host `fsck.fat`/`mcopy` + fresh-boot persistence (`docs/WRITABLE_FAT32_POLICY.md`) |
| Dual-CR3 child processes & redirected stdout (`EXTM19.EXE` + `EXTM19C.EXE`) | Verified (CI Run #65, `v0.2.36`, `a4f2627`: `parent_cr3=0x800000`, `child_cr3=0x803000`, `blk_wr=64`, `xcr3_sw=12`, `pfn=33->33`) | Not yet implemented | Isolated 4-level PML4 `CR3` per process, `2,048 B` kernel anonymous pipes with preemptive blocking write/read + `ERROR_BROKEN_PIPE` EOF, `CreatePipe`/`SetHandleInformation`/`CreateProcessA`/`GetExitCodeProcess`, `0` leaked PFN frames (`docs/PROCESS_AND_PIPE_POLICY.md`) |
| First external Ring 3 GUI application (`EXTM20.EXE`) | Implemented (`v0.2.37`, pending CI headless QMP run) | Kernel shell only | PE32+ `USER32.DLL` (`27` exports, pure Ring 3 `GetMessageW`/`DispatchMessageW`, no `KeUserModeCallback`) + `GDI32.DLL` (`12` exports), Shadow SSDT64 `0x1006..0x1015`, serial-synced QMP `screendump` PPM P6 pixel/delta check (`tools/run_m20_qmp.py`, `docs/GUI_AND_QMP_POLICY.md`) |

## 4. CI Verification & Explicit Scope Boundaries

- **Deterministic Guest Completion & Strict Output Oracle:** Both `qemu-system-x86_64` (`[CI64]`) and `qemu-system-i386` (`[CI32]`) signal completion via `isa-debug-exit` (`33` pass / `35` fail), verified by `tools/verify_qemu_log.sh` including byte-for-byte `XXD.EXE` output comparison and `18/18` amd64 + `5/5` M20 GUI + `4/4` i386 + `5/5` i386-fallback negative log-mutation self-tests, plus `6/6` negative PPM P6 pixel mutations in `tools/run_m20_qmp.py --self-test`.
- **Tested Compatibility Surface vs. Full Windows:** `KERNEL32.DLL` (`86` exports), `MSVCRT.DLL` (`138` exports, 48-byte `_iobuf` + buffered `FILE *` stdio with redirected-stdout `STATUS_PENDING` backoff), `USER32.DLL` (`27` exports, pure Ring 3 message pump), and `GDI32.DLL` (`12` exports, tracked brushes/DCs) cover the verified MinGW-w64 external targets (`EXTHELLO.EXE`, `EXTM12.EXE`, `EXTCKSUM.EXE`, unmodified `XXD.EXE`, `EXTM17.EXE`, `EXTM18.EXE`, `EXTM19.EXE`, `EXTM19C.EXE`, and `EXTM20.EXE`), not arbitrary Win32/CRT/GUI applications.
- **Current Limitations:** Uniprocessor only (no SMP/APIC/TLB shootdown); Ring 0 interrupts defer rescheduling until user-mode return; FAT32 writes are bounded to `\APEX\<8.3>` without LFN/rename/delete/journaling; anonymous pipes are fixed at `2,048 B` without named pipes, overlapped I/O, or stdin redirection; Ring 3 GUI is bounded to `16` windows, `32` solid brushes, and `16` DCs without DIB sections, mouse-click routing, or `KeUserModeCallback`; integrated `XXD.EXE` GUI+storage workflow (`M21`) remains next on `docs/ROADMAP_M18_M21.md`; `i386` dynamic-linking/CRT parity is tracked separately.
