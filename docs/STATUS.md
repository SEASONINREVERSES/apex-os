# Auberon-OS Component Maturity Matrix (v0.2.26)

This document summarizes the verified build, host-test, and QEMU guest-runtime status of **Auberon-OS** (formerly Project Monolith: Apex) across `amd64` and `i386` as of **v0.2.26** (Milestones 1–11 complete).

## 1. Architecture & Build Coverage

| Component | amd64 | i386 | Verification |
| :--- | :--- | :--- | :--- |
| Multiboot v1 -> Protected / Long Mode bootstrap | Verified | Verified | `qemu-system-x86_64`, `qemu-system-i386` in CI |
| Freestanding Clang / GCC kernel builds | Verified (`RELEASE` + `RELAY=1`) | Verified | CI Steps 5–7 |
| FAT32 disk image & Registry Hive (`SYSTEM.HIV`) | Verified | Verified | `tools/mkdisk.py`, `host_mkhive --verify`, guest mount |
| TJF journaled FS (USA fixup, torn-write, ARIES WAL) | Verified | Verified | `host_tjfutil` + guest `[TJF]` PASS on both arches |
| Security Reference Monitor (DACL/SACL/Deny precedence) | Verified | Verified | Guest `[SE]` PASS on both arches |
| COM `IUnknown` vtable ABI self-test | N/A | Verified | Guest `[COM]` PASS on `i386` |

## 2. Memory Management & Protection

| Capability | amd64 | i386 | Notes |
| :--- | :--- | :--- | :--- |
| Strict W^X image loading (RW -> final section perms) | Verified | Verified | RWX sections and pairwise page-rounded overlaps rejected |
| Hardware NX enforcement | Verified (`EFER.NXE`, bit 63) | Not supported on non-PAE | Documented in `docs/I386_MEMORY_PROTECTION_POLICY.md`; non-PAE 32-bit paging enforces RO on headers/`.text` and RW on `.data`, but lacks a hardware NX bit |
| Atomic `Mm64ProtectUserRegion` (preflight + apply) | Verified (`[PROT64]`) | N/A | Interrupts masked across both passes; mapped-hole-mapped leaves prior PTEs & Ring 3 writability intact |
| Mid-process failure rollback & PT reclamation | Verified (`[ROLLBACK64]`, `[ADV64]`) | Partial (VAD/frame free) | `amd64` sweeps alloc (`0..15`), map (`0..5`), and protect (`0..2`) across 2 MiB PD boundary with 0 leaked frames and unrelated mappings intact |
| Ring 3 `RW+NX -> RX` transition & fault verification | Verified (`[WXTRANS64]`) | Host `mprotect` `SIGSEGV` (`host_pe32test`) | `amd64` proves live RX execution (`0x1337`) and post-RX write `#PF` (`CR2=0x171000000`) |

## 3. PE Loader, Dependencies & Ring 3 Execution

| Capability | amd64 | i386 | Notes |
| :--- | :--- | :--- | :--- |
| Shared `lib/apex_ldr/ldr.c` bounds & overflow safety | Verified (64-bit ASan+UBSan) | Verified (`-m32`) | `host_ldrtest` + `host_ldrfuzz` (20,000 per-op invariant checks) |
| Raw `base/ntos/mm/pe.c` validation & relocations | Host 64-bit ASan+UBSan | Host `-m32` + Guest `[MM32]` | Rejects truncated headers/section tables, overflowing ranges, malformed reloc blocks, OOB patch targets |
| Zero-RVA export rejection & cyclic import rejection | Verified (`[DEPS64]`) | Verified (`host_ldrtest32`) | Documented in `docs/LDR_DEPENDENCY_POLICY.md`; explicit `LOADING`/`LOADED` states + `RefCount` rollback |
| Ring 3 `SYSCALL` / `SYSENTER` exit-status fidelity | Verified (`[EXIT64]`) | Verified (`[PS] Disk PE`) | `amd64` preserves SysV caller-saved GPRs; `i386` restores `EFLAGS.IF` (`sti`) on `SYSENTER` exit |
| External MinGW-w64 PE32+ target (`EXTHELLO.EXE`) | Verified (`[EXTCOMPAT64]`) | Not yet implemented | Independently compiled via `x86_64-w64-mingw32-gcc`; binds 6 `KERNEL32.dll` imports; see `docs/EXTERNAL_COMPATIBILITY_TARGET.md` for scope limits |

## 4. CI Verification & Known Limitations

- **Deterministic Guest Completion:** Both `qemu-system-x86_64` (`[CI64]`) and `qemu-system-i386` (`[CI32]`) signal completion via QEMU's `isa-debug-exit` device (exit code `33` on pass, `35` on fail), verified alongside `tools/verify_qemu_log.sh` and negative log-mutation self-tests.
- **Cooperative Scheduling / Uniprocessor Synchronization:** Kernel scheduling remains cooperative (`Ke64YieldToNextThread`) with uniprocessor `cli`/`sti` critical sections; timer-driven preemption and SMP spinlocks are planned for future milestones.
- **Win32 API Surface:** Ring 3 `KERNEL32.DLL` currently exports 6 functions (`GetStdHandle`, `WriteConsoleA`, `SetLastError`, `GetLastError`, `GetTickCount64`, `ExitProcess`). CRT DLLs (`msvcrt.dll`/`ucrtbase.dll`), `DllMain` invocation, TLS callbacks, and `.pdata` SEH unwind registration are not yet implemented.

## Milestone 14 (`v0.2.31`) — Timer-Driven Preemption & Synchronization (Uniprocessor AMD64)
- Implemented uniprocessor interrupt-save IRQL spinlocks (`Ke64AcquireSpinLockIrqSave` / `Ke64ReleaseSpinLockIrqRestore`) protecting scheduler, VMM, PFN, and dynamic loader state (`docs/PREEMPTION_AND_SYNCHRONIZATION_POLICY.md`).
- Enabled hardware PIT IRQ0 (`200 Hz`) Ring 3 preemption with full GPR + 512-byte `FXSAVE`/`FXRSTOR` SSE2/x87 + per-thread `TEB64` `IA32_GS_BASE` context preservation.
- Verified via `[PREEMPT64]` dual-thread Ring 3 mutual-progress contention test with zero voluntary yields, repeated user/kernel `SYSCALL` transitions, shared-state failure paths, and `0 leaked pages`.

## Milestone 15 — i386 PAE and Hardware NX (v0.2.31)
- Switched `i386` bootstrap (`base/boot/boot.S`) and VMM (`base/ntos/mm/vmm.c`) to 3-level 64-bit PAE paging (`CR4.PAE=1`) with CPUID-guarded `IA32_EFER.NXE=1` and bit-63 `PTE_PAE_NX` enforcement.
- Added Ring 3 hardware fault containment (`base/ntos/ke/idt.c`, `base/ntos/ps/ps.c`) and real Ring 3 execution tests in `base/ntos/init/main.c` proving RX exec success, NX data `#PF` (`ErrCode=0x15`), and RO code write `#PF` (`ErrCode=0x07`).
- Updated `tools/verify_qemu_log.sh --i386`, `tools/build_and_boot.sh`, and `docs/I386_MEMORY_PROTECTION_POLICY.md`.

## Milestone 16 — Unmodified Third-Party Console Utility (v0.2.31)
- Pinned unmodified upstream `vim/src/xxd/xxd.c` (`v9.1.1616`, commit `eeef7c77436a78cd27047b0f5fa6925d56de3cb0`, Vim License) via `tools/fetch_m16_xxd.sh`.
- Upgraded `MSVCRT.DLL` (121 exports) with exact 48-byte MinGW `_iobuf`, buffered `FILE *` stdio (`fopen`/`fgetc`/`_filbuf`/`fread`/`fclose`/`feof`/`ferror`/`perror`), full width/precision `vfprintf`, `strtol`, and `ctype` tables, plus `SetConsoleMode`/`GetConsoleOutputCP` in `KERNEL32.DLL` (78 exports).
- Verified `XXD.EXE \APEX\M16FIX.TXT` exact 3-line hex dump and 0-page-leak termination in Ring 3 (`[EXTM16_64]`) and documented exercised imports and limitations in `docs/THIRD_PARTY_UTILITY_COMPAT.md`.
