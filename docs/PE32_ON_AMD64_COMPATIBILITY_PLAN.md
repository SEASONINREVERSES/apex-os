# Paragon OS PE32-on-AMD64 32-Bit Compatibility Subsystem Plan (`v0.4.0-rc1`)

This document is the **Milestone 29 architecture and feasibility assessment** for executing **32-bit x86 (`i386` / PE32) user-mode Windows applications on the AMD64 kernel** (a clean-room WOW64-style subsystem).

> **Scope & Release Notice:** **Working PE32 execution on AMD64 is explicitly NOT a `v0.4.0` release requirement.** No compatibility-mode GDT entries, 32-bit syscall thunks, or user-mode 32-bit DLLs are enabled in `v0.4.0`. This document defines the technical design, confirmed reusable components, unresolved questions, security boundaries, and staged acceptance plan for future post-`v0.4.0` work.

## 1. Architectural Relationship to the Deprecated i386 Kernel

Retiring the standalone **32-bit x86 (`i386`) kernel** (preserved separately from tag `i386-freeze-v0.2.38c`, commit `42b154ea93884e05ad7ede6e60aeb91dc2568467`) does **not** eliminate future support for 32-bit Windows user-mode binaries. On `x86_64` hardware, Long Mode natively supports **IA-32e Compatibility Mode** (`CS.L = 0`, `CS.D/B = 1`, `EFER.LMA = 1`), executing unprivileged 32-bit ring-3 instructions directly atop the 64-bit PML4 kernel without dual-kernel maintenance.

32-bit **kernel-mode drivers** (`.sys`) remain explicitly out of scope.

## 2. First Implementation Target

> **Load and execute one minimal external 32-bit PE executable on the AMD64 kernel, exercise a small documented API subset, exit cleanly, and verify isolation and resource cleanup in CI.**

Concretely, the Phase 1 prototype target is an independently compiled `-m32` / `i686-w64-mingw32-gcc` `-nostdlib` console PE32 executable (`EXTHELLO32.EXE`) importing only a minimal `KERNEL32.DLL` (`32-bit`) subset (`GetStdHandle`, `WriteConsoleA`, `SetLastError`, `GetLastError`, `GetTickCount64` or `GetTickCount`, `ExitProcess`), mapped strictly below `4 GiB` with W^X/NX enforced, returning exit code `0` with `0` leaked pages/handles under dual-CR3 isolation.

## 3. Compatibility-Mode Entry, Return & Thread-Context Handling

### Current GDT & `IA32_STAR` Conflict (Verified on `v0.4.0-rc1`)

In `base/ntos/ke/amd64/arch64.c` (lines `457`, `490`–`512`) and `public/include/arch/amd64/apex_arch64.h` (lines `13`–`19`), the active 64-bit GDT has **7 entries** (`g_Gdt64[7]`):

| Index | Selector | Name | Descriptor | Mode / Role |
| ---: | :--- | :--- | :--- | :--- |
| `0` | `0x00` | `KGDT64_NULL` | `0x0000000000000000` | Null descriptor |
| `1` | `0x08` | `KGDT64_R0_CODE` | `0x00AF9A000000FFFF` | Ring 0 64-bit code (`L=1, D=0`) |
| `2` | `0x10` | `KGDT64_R0_DATA` | `0x00CF92000000FFFF` | Ring 0 data |
| `3` | `0x18` (`0x1B` RPL3) | `KGDT64_R3_DATA` | `0x00CFF2000000FFFF` | Ring 3 data (`D/B=1`, 4 GiB flat) |
| `4` | `0x20` (`0x23` RPL3) | `KGDT64_R3_CODE` | `0x00AFFA000000FFFF` | Ring 3 64-bit code (`L=1, D=0`) |
| `5..6` | `0x28` | `KGDT64_TSS` | 16-byte `TSS64` | System task state segment |

- **Missing descriptor:** There is currently **no 32-bit Ring 3 compatibility-mode code descriptor** (`L=0, D/B=1, DPL=3`, flat base `0`, limit `4 GiB`: `0x00CFFA000000FFFF`).
- **`IA32_STAR` ordering constraint:** Currently `IA32_STAR = (0x0010 << 48) | (0x0008 << 32)` (`arch64.c:525`). On AMD64, `sysretq` loads `CS = STAR[63:48] + 16 | 3` (`0x23`) and `SS = STAR[63:48] + 8 | 3` (`0x1B`), while **32-bit `sysretl` loads `CS = STAR[63:48] + 0 | 3` (`0x13`)**, which collides with `KGDT64_R0_DATA` (`0x10`).
- **Required change (two clean options):**
  1. **Preferred (standard NT/Linux layout):** Expand `g_Gdt64` to add `KGDT64_R3_CMCODE` (`0x00CFFA000000FFFF`) immediately before `KGDT64_R3_DATA` and `KGDT64_R3_CODE` (`[3]=R3_CMCODE 0x18|3`, `[4]=R3_DATA 0x20|3`, `[5]=R3_CODE 0x28|3`, `[6..7]=TSS64 0x30`), setting `STAR[63:48] = 0x18` so `sysretl` -> `0x1B`/`0x23` and `sysretq` -> `0x2B`/`0x23`.
  2. **Minimal initial return path:** Keep existing `KGDT64_R3_DATA`/`CODE` intact, append `KGDT64_R3_CMCODE` at `[7]` (`0x38|3`), and always enter/return to compatibility-mode threads via **`iretq`** (since `KTRAP_FRAME64` already stores full `CS`/`SS`/`RSP`/`RIP`/`RFLAGS`).
- **Per-thread context (`KTRAP_FRAME64`, `176 B`):** Upper 32 bits of `RAX`–`RDI`, `RSP`, and `RIP` must be zero-extended on initial entry and sanitized on context restore. Existing `FXSAVE`/`FXRSTOR` state covers x87 + `XMM0`–`XMM7` for 32-bit SSE/SSE2 threads; `R8`–`R15` and `XMM8`–`XMM15` are unreachable in compatibility mode and must be zeroed on process creation to prevent kernel/cross-process leakage.
- **Per-thread `TEB32` segment (`FS`):** 32-bit Windows ABI accesses `TEB32` via `fs:[0x00]` (SEH chain), `fs:[0x18]` (self pointer), `fs:[0x30]` (`PEB32`), and `fs:[0x34]` (`LastErrorValue`). On AMD64, this requires a 32-bit GDT data descriptor (`KGDT64_R3_CMTEB`) whose base is updated on context switch to the thread's `< 4 GiB` `TEB32` page, or writing `MSR IA32_FS_BASE` (verified safe under QEMU TCG and bare metal when `FS` is loaded with a flat data selector before updating `IA32_FS_BASE` — note reloading `FS` zeros the hidden base, so context switch must write `IA32_FS_BASE` *after* segment load).

## 4. 32-Bit Process Address Space & Pointer Validation

- **Address-space ceiling:** Current AMD64 user boundary is `MM_USER_PROBE_ADDRESS64 = 0x00007FFFFFFF0000ULL` (kernel text at `0xFFFFFFFF80000000ULL`, direct physical map at `0xFFFF800000000000ULL`). A PE32 process must enforce a strict **low user VA ceiling** matching NT 32-bit layout: **`MM_USER_PROBE_ADDRESS32 = 0x7FFF0000ULL`** (`2 GiB` default, `LARGEADDRESSAWARE` optional `0xFFFE0000ULL` only as a future opt-in).
- **Mandatory below-4-GiB mappings:** Every object visible to 32-bit code must be allocated below `0x7FFF0000ULL`:
  - PE32 main image (default `0x00400000`) and 32-bit DLLs (e.g., `0x70000000`–`0x7FFE0000`)
  - User thread stacks (`ESP` 16-byte aligned at entry / 4-byte minimum per cdecl/stdcall)
  - `PEB32`, `TEB32`, command-line ANSI/UTF-16 strings, and Process Heap
  - `VirtualAlloc` allocations and `CreateDIBSection` backing pixels
  - Zero-page guard (`0x00000000`–`0x0000FFFF` permanently unmapped, preventing low-address null-deref exploits)
- **Pointer validation:** All 32-bit pointers entering the kernel or a 64-bit thunk must be **zero-extended from `uint32_t`** (never sign-extended `int32_t -> uint64_t`), overflow-checked (`ptr + len >= ptr`), and bounded strictly by `ptr + len <= MM_USER_PROBE_ADDRESS32` before calling `ProbeForRead`/`ProbeForWrite` inside `APEX_TRY`.
- **W^X & NX parity:** Because Compatibility Mode uses the AMD64 4-level PML4 page tables, hardware NX (`EFER.NXE`, PTE bit 63) and strict W^X (`RW+NX` -> `RX` or `RO`, zero `RWX` sections, pairwise page-overlap rejection) apply automatically with no PAE special cases.

## 5. PE32 Executable & DLL Loading

- **Machine & Magic detection:** Inspect `IMAGE_FILE_HEADER.Machine` (`0x014C` `IMAGE_FILE_MACHINE_I386` vs `0x8664` `IMAGE_FILE_MACHINE_AMD64`) and `OptionalHeader.Magic` (`0x010B` PE32 vs `0x020B` PE32+). Reject cross-architecture DLL imports deterministically (`STATUS_INVALID_IMAGE_FORMAT` / `ERROR_BAD_EXE_FORMAT = 193`).
- **Existing reusable code:**
  - `public/include/apex_pe.h` (`153` lines) — already defines PE32 structures shared by `apex_ldr.h`, `pe.c`, AMD64, and host tests.
  - `base/ntos/mm/pe.c` (`382` lines) — implements `PeComputeChecksum`, `PeLoadImage`, and `PeGetExportAddress` (`PE32_MAX_IMAGE_SIZE = 64 MiB`, `PE32_MAX_SECTIONS = 96`), with strict W^X and pairwise page-overlap checks already verified on 64-bit ASan+UBSan and `-m32` host runs by `tools/host_pe32test.c` (`369` lines).
  - `lib/apex_ldr/ldr.c` — shared loader graph/bounds logic, already fuzzed `20,000` ops on both 64-bit and `-m32`.
- **Gaps to close in `pe.c` for real external PE32 apps:**
  1. Decouple physical/virtual mapping callbacks in `PeLoadImage` from i386 `VmmMapPage` so AMD64 `vmm64.c` can supply low-`<2 GiB` 4-level PML4 callbacks (`Mm64AllocAndMapUserRangeLow`).
  2. Support `IMAGE_REL_BASED_HIGHLOW` (type 3) base relocations when a PE32 DLL cannot take its preferred base.
  3. Parse 32-bit `IMAGE_IMPORT_DESCRIPTOR` / 32-bit `IMAGE_THUNK_DATA32` (`ordinal` bit `0x80000000`) to bind against 32-bit compatibility DLLs stored in a distinct directory (e.g., `\APEX\SYSWOW32\`, keeping `\APEX\` strictly PE32+ to avoid filename collisions).

## 6. Required 32-Bit User-Mode DLL Interfaces

Two viable delivery architectures exist:

| Approach | Description | Pros | Cons |
| :--- | :--- | :--- | :--- |
| **A. Thin 32-bit PE32 DLLs -> Kernel WOW64 Gate** | Compile minimal `KERNEL32.DLL` (and later `MSVCRT.DLL`, `USER32.DLL`, `GDI32.DLL`) as PE32 under `i686-w64-mingw32-gcc`, issuing a dedicated 32-bit trap gate (`int 0x2E` or `int 0x80` / Heaven's Gate) directly into AMD64 kernel thunk handlers. | Smallest moving parts; zero mixed-mode 32/64 user-mode loader complexity; matches current `kernel32_pe64.c` architecture (`zero KeUserModeCallback`). | Every marshalled struct needs a kernel thunk routine inside `arch64.c` (increases Ring 0 attack surface slightly unless strictly audited). |
| **B. User-mode WOW64 Thunk Layer ("Heaven's Gate")** | 32-bit DLLs call a `wow64.dll` far-jmp (`jmp 0x23:addr`) into 64-bit user-mode thunks that reuse the existing 64-bit `syscall` ABI. | Zero new Ring 0 syscall ABI; reuses existing `SYSCALL64_*` handlers verbatim; keeps struct marshalling in Ring 3. | Requires dual 32-bit + 64-bit stacks per thread, mixed-mode PE loader (`PEB64` + `PEB32`, `TEB64` + `TEB32`), and careful exception unwinding across far jumps. |

**Recommendation for Phase 1 (`EXTHELLO32.EXE`):** **Approach A** (thin PE32 `KERNEL32.DLL` -> kernel `int 0x2E` compatibility handler validated by `APEX_TRY` + `ProbeForRead`/`Write` below `0x7FFF0000ULL`), because it achieves the first target with minimal code, preserves strict single-mode Ring 3 stacks, and keeps the kernel thunk table under ~10 syscalls. Re-evaluate Approach B only if full `USER32`/`GDI32`/`MSVCRT` parity is pursued later.

**Initial 32-bit DLL staging:**
- Stage 1: `\APEX\SYSWOW32\KERNEL32.DLL` (`6`–`15` exports: `GetStdHandle`, `WriteConsoleA`, `WriteFile`, `ReadFile`, `CloseHandle`, `CreateFileA`, `SetLastError`, `GetLastError`, `GetTickCount`, `GetTickCount64`, `VirtualAlloc`, `VirtualFree`, `GetProcessHeap`, `HeapAlloc`, `HeapFree`, `ExitProcess`).
- Stage 2 (optional follow-on): `\APEX\SYSWOW32\MSVCRT.DLL` (minimal stdio/malloc/string subset).
- Stage 3 (optional follow-on): `\APEX\SYSWOW32\USER32.DLL` + `GDI32.DLL` (preserving stateless 2-section `GDI32.DLL` and zero `KeUserModeCallback`).

## 7. System-Call Transitions, ABI Differences & Structure Marshalling

- **Why `syscall` is NOT portable from 32-bit Compatibility Mode:** AMD CPUs support `syscall` in Compatibility Mode, while Intel CPUs raise `#UD` (`IA32_CSTAR` is AMD-only). Under QEMU TCG (`-cpu qemu64`), relying on `syscall` from 32-bit mode breaks portability. **Use a DPL=3 IDT interrupt gate (`int 0x2E`, matching NT's legacy 32-bit trap vector)** for universal Intel/AMD/QEMU compatibility; the CPU automatically switches to 64-bit Ring 0 (`KGDT64_R0_CODE`, `RSP0` from `TSS64`), pushes `SS/RSP/RFLAGS/CS/RIP`, and `arch64_asm.S` already handles `swapgs` when `(CS & 3) == 3`.
- **Calling-convention differences:**
  - Win32 x86 DLL exports use **`__stdcall`** (callee-cleans stack, return in `EAX` or `EDX:EAX` for 64-bit values like `GetTickCount64`), except variadic CRT functions (`__cdecl`, caller-cleans). Compare to Win64 **`ms_abi`** (`RCX, RDX, R8, R9` + 32-byte shadow space, caller-cleans).
  - For `int 0x2E`: `EAX` = syscall ordinal, `EDX` = pointer to 32-bit argument block (or `EBX`/`ECX`/`EDX`/`ESI` for up to 4 register args, zero-extended to `uint64_t` in Ring 0).
- **Structures requiring explicit 32->64 widening & alignment marshalling:**
  - Pointer-sized fields (`HANDLE`, `HWND`, `HDC`, `HGDIOBJ`, `SIZE_T`, `PVOID`, `LPARAM`, `WPARAM`): `4 B` in PE32 vs `8 B` in PE32+.
  - `STARTUPINFOA` (`68 B` 32-bit vs `104 B` 64-bit), `PROCESS_INFORMATION` (`16 B` vs `24 B`), `SECURITY_ATTRIBUTES` (`12 B` vs `24 B`), `OVERLAPPED` (`20 B` vs `32 B`).
  - `MSG` (`28 B` vs `48 B`), `WNDCLASSW` (`40 B` vs `72 B`), `PAINTSTRUCT` (`64 B` vs `72 B`).
  - Handle values: Paragon OS AMD64 handles (`0x100..0x10F` files, `0x400..0x507` pipes, `0x600+` sync, `0xFFFFFFF4..0xFFFFFFF6` std handles, and small integer process/window/GDI indices) **already fit in 32 bits** — preserve this invariant so 32-bit `HANDLE` truncation never loses bits! (Standard pseudo-handle `INVALID_HANDLE_VALUE` must be sign-checked as `0xFFFFFFFFU` in 32-bit -> `0xFFFFFFFFFFFFFFFFULL` internally.)

## 8. Process/Thread Environment, Exceptions & Cleanup

- **`PEB32` & `TEB32`:** Minimal 4 KiB pages below `0x7FFF0000ULL` holding `ImageBaseAddress` (`uint32_t`), `ProcessHeap` (`uint32_t`), command-line pointer, `Self` (`fs:[0x18]`), `ProcessEnvironmentBlock` (`fs:[0x30]`), and `LastErrorValue` (`fs:[0x34]`).
- **Exception handling:**
  - **Kernel traps** (`#PF`/`#GP` during `copy_from_user` / `copy_to_user`) continue to use existing `KiTryDispatchSehTrap` (`lib/apex_seh/seh.c`).
  - **Ring 3 faults in 32-bit processes:** Initially terminate only the faulting child via `Ps64TerminateCurrentNative(fault_st)` (exact same isolation model verified for AMD64 in M29 `EXTM29L.EXE --fault` -> `0xC0000005`). Full x86 `fs:[0]` chain-based Ring 3 SEH dispatch is deferred past Phase 1.
- **Resource cleanup:** Reuse existing `ps64_release_proc_handles(cur_p)`, `gui64_cleanup_proc(cur_p)`, and `Mm64DestroyAddressSpace(cur_p)` verbatim — both handle tables and PML4 page frames are tracked identically regardless of `IsWow32` process flag.

## 9. Confirmed Reuse Candidates from the Frozen i386 Baseline (`i386-freeze-v0.2.38c`)

| Asset | Status on `main` (`v0.4.0-rc1`) | Reuse Verdict | Notes |
| :--- | :--- | :--- | :--- |
| `public/include/apex_pe.h` (`153` lines) | **Retained** | **Direct reuse** | PE32/PE32+ header & directory definitions |
| `base/ntos/mm/pe.c` (`382` lines) | **Retained** | **Reuse with adapter** | Abstract `VmmMapPage` into mapping callbacks; add `HIGHLOW` relocs & 32-bit IAT binding |
| `tools/host_pe32test.c` (`369` lines) | **Retained** | **Direct reuse** | Host `mmap(MAP_32BIT)` + `mprotect` W^X/overlap test harness (64-bit ASan+UBSan & `-m32`) |
| `lib/apex_ldr/ldr.c` + `-m32` `host_ldrtest`/`host_ldrfuzz` | **Retained** | **Direct reuse** | 32-bit arithmetic & `size_t` overflow validation (`20,000` ops) |
| `tools/mkpe32.py` | **Retained** | **Direct reuse** | Synthetic PE32 fixture generator for negative loader tests (malformed headers, RWX, overlap) |
| `base/ntos/ke/ssdt.c` (frozen i386 `int 0x2E`) | **Retained (dormant)** | **Reference only** | Concept reference for `int 0x2E` trap table; do NOT link 32-bit ASM directly into AMD64 |
| `base/boot/boot.S`, `vmm.c`, `pfn.c`, `hal_pic/pit/serial.c`, `gdt.c`, `idt.c`, `sched.c` | **Retained (dormant)** | **Do NOT reuse** | Standalone i386 kernel infrastructure superseded by AMD64 (`vmm64.c`, `arch64.c`, `sched64.c`) |

## 10. Security Boundaries & Required Negative Tests

Before any future PE32 milestone is accepted in CI, it **must** ship automated negative tests proving:

1. **Pointer truncation & sign-extension escape:** Passing `0x80000000U`, `0xFFFFF000U`, or `0x7FFF0000U` from 32-bit code must never sign-extend to `0xFFFFFFFF80000000ULL` (`KERNEL_TEXT_BASE`) or bypass `MM_USER_PROBE_ADDRESS32`.
2. **Upper-32-bit register pollution:** Garbage left in `RAX`–`RDI` or syscalls attempting `retf` / far-call into `KGDT64_R3_CODE` (`0x23`) — either explicitly disallowed (per-process `IsWow32` check rejecting 64-bit `syscall` from `IsWow32` processes!) or isolated via full 64-bit boundary checks.
3. **32-bit `syscall` (`#UD`) containment:** If a 32-bit binary executes `syscall` on a CPU/mode where unsupported, `#UD` terminates only the 32-bit child (`STATUS_ILLEGAL_INSTRUCTION = 0xC000001D`) with zero kernel panic or leak.
4. **W^X & malformed PE32 rejection:** RWX section, page-rounded overlap, PE32+ DLL imported by PE32 EXE (and vice versa), image base `>= 0x7FFF0000U`, and integer-overflow `SizeOfImage` all rejected cleanly (`0` leaked frames).
5. **Non-owner/invalid handle & child fault containment:** Same leak-on-exit (`--leak`) and Ring 3 `#PF` (`--fault` -> `0xC0000005`) isolation tests verified in M29, confirming a faulting 32-bit child cannot corrupt the 64-bit parent or host kernel.
6. **Direct zero-page access (`0x00000000`–`0x0000FFFF`):** Guaranteed `#PF` in compatibility mode.

## 11. Unresolved Questions & Dependencies

1. **Toolchain installation in CI:** Adding `gcc-mingw-w64-i686` (`i686-w64-mingw32-gcc`) to `.github/workflows/ci.yml` for independent external PE32 compilation (or `-m32` interim fixtures via `mkpe32.py`).
2. **Cross-mode `retf` policy:** Whether `IsWow32` processes should strictly reject 64-bit `syscall` instructions (`if (cur_p->IsWow32) return STATUS_ACCESS_DENIED;`) when using Approach A to eliminate dual-ABI confusion.
3. **`FS` base save/restore cost & QEMU TCG verification:** Confirming `IA32_FS_BASE` vs dynamic GDT `KGDT64_R3_CMTEB` descriptor works identically under QEMU TCG (`-cpu qemu64`) and real Intel/AMD silicon across `200 Hz` PIT preemption.
4. **32-bit `fs:[0]` SEH priority:** Determining whether targeted external 32-bit C utilities require Ring 3 SEH frame unwinding or only flat `setjmp`/`longjmp` + CRT `errno`.
5. **Dual-directory path lookup:** Defining whether `CreateProcessA` and `LoadLibraryA` automatically redirect `\APEX\KERNEL32.DLL` -> `\APEX\SYSWOW32\KERNEL32.DLL` for `IsWow32` processes (matching Windows file-system redirection in miniature).

## 12. Staged Post-`v0.4.0` Acceptance Milestones (Proposed)

| Stage | Deliverable | Acceptance Gate |
| :--- | :--- | :--- |
| **Stage W1** | `KGDT64_R3_CMCODE` GDT entry, `IsWow32` flag, `int 0x2E` trap gate, `MM_USER_PROBE_ADDRESS32` guard, decoupled `PeLoadImage` low-VA adapter | Boot `EXTHELLO32.EXE` (minimal external `i686-w64-mingw32-gcc` PE32), print output via `SYSWOW32\KERNEL32.DLL`, exit `0`, `0` leaked frames/handles, reject RWX/cross-arch/high-VA/sign-extension negative tests in CI |
| **Stage W2** | 32-bit `TEB32`/`FS` base switching under `200 Hz` preemption, `VirtualAlloc`/`HeapAlloc`, file I/O + blocking pipe redirection (`STARTUPINFOA`/`PROCESS_INFORMATION` marshalling) | Cross-bitness parent/child execution (64-bit parent launching 32-bit child over redirected `stdin`/`stdout`/`stderr` pipes) + `--leak` / `--fault` cleanup gates |
| **Stage W3** | Minimal `SYSWOW32\MSVCRT.DLL` + first unmodified upstream 32-bit CLI utility (e.g., 32-bit `XXD32.EXE`) | Byte-for-byte host oracle parity + `fsck.fat -n` persistence |
| **Stage W4** | Decision gate on Approach B (user-mode thunk layer) & optional 32-bit `USER32`/`GDI32` | Only if real 32-bit GUI target justifies maintenance cost |
