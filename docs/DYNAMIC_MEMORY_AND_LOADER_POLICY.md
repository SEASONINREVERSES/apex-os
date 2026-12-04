# Auberon-OS Milestone 12: Dynamic Memory and Runtime DLL Loader Policy (v0.2.27)

This document defines the supported initial subset of Win32 AMD64 dynamic memory, process heap, and runtime DLL loading semantics implemented in `KERNEL32.DLL` (`base/subsys/kernel32_pe64.c`) and the AMD64 executive (`base/ntos/mm/amd64/vmm64.c`, `base/ntos/ke/amd64/arch64.c`, `lib/apex_ldr/ldr.c`).

## 1. Virtual Memory APIs (`VirtualAlloc`, `VirtualFree`, `VirtualProtect`)

- **Supported allocation types:** `MEM_COMMIT`, `MEM_RESERVE`, and `MEM_COMMIT | MEM_RESERVE`. Both reserve and commit eagerly back 4 KiB zero-initialized physical frames in the current process PML4.
- **Address selection:** `lpAddress == NULL` allocates a 64 KiB-aligned user region in `[0x0000000120000000, 0x0000000140000000)`. Non-NULL `lpAddress` is validated against `[0x10000, MM_USER_PROBE_ADDRESS64)`, checked for arithmetic overflow, and rejected with `ERROR_INVALID_ADDRESS` (`STATUS_CONFLICTING_ADDRESSES`) if any page in the requested range is already mapped.
- **Strict W^X enforcement:** Supported protections are `PAGE_READONLY` (`0x02`), `PAGE_READWRITE` (`0x04`), and `PAGE_EXECUTE_READ` (`0x20`). `PAGE_EXECUTE_READWRITE` (`0x40`) and unsupported protection flags are rejected at both `VirtualAlloc` and `VirtualProtect` with `ERROR_INVALID_PARAMETER` (`87`).
- **Atomic protection updates:** `VirtualProtect` requires a non-NULL `lpflOldProtect`, queries the existing PTE flags via `SYSCALL64_QUERY_VM_PROT`, and commits new protections via the atomic two-pass `Mm64ProtectUserRegion` preflight/apply path.
- **Release semantics:** `VirtualFree(lpAddress, 0, MEM_RELEASE)` unmaps and frees tracked allocations and rejects untracked, already-freed, or non-zero-size release requests with `ERROR_INVALID_PARAMETER`.

## 2. Process Heap APIs

- **Supported APIs:** `GetProcessHeap`, `HeapCreate`, `HeapDestroy`, `HeapAlloc`, `HeapReAlloc`, `HeapFree`.
- **Backing store:** `GetProcessHeap` lazily allocates a 256 KiB RW+NX arena via `VirtualAlloc` and caches the handle in `PEB64->ProcessHeap` (`+0x30`). `HeapCreate` supports independent arenas up to 1 MiB.
- **Allocation semantics:** 16-byte aligned blocks with first-fit splitting, adjacent free-block coalescing on `HeapFree`, and `HEAP_ZERO_MEMORY` (`0x08`) support.

## 3. Runtime Dynamic Loader (`LoadLibraryA`, `GetProcAddress`, `FreeLibrary`)

- **State machine and `DllMain` boundary:**
  1. `LoadLibraryA` invokes `SYSCALL64_LDR_LOAD_DLL`. The kernel checks the per-process loader registry (`lib/apex_ldr/ldr.c`):
     - If the module is already `APEX_LDR_STATE_LOADED`, its `RefCount` is incremented and `NeedsDllMain = 0` is returned (`DllMain` is not re-executed).
     - If the module is currently `APEX_LDR_STATE_LOADING`, the call is rejected with `STATUS_DLL_INIT_FAILED` (`ERROR_DLL_INIT_FAILED = 1114`).
     - Otherwise, the kernel snapshots loader state (`LdrSnapshotState`), marks the slot `APEX_LDR_STATE_LOADING`, maps/relocates/binds imports from `\APEX\<NAME>`, applies strict W^X/NX section protections, and stages the image while keeping the slot in `APEX_LDR_STATE_LOADING`.
  2. **Ring 3 execution outside kernel locks:** `KERNEL32.DLL` executes `DllMain(hModule, DLL_PROCESS_ATTACH, NULL)` in Ring 3 using the Win64 `ms_abi` calling convention, completely outside kernel execution or locks.
  3. **Commit or atomic rollback:** `KERNEL32.DLL` calls `SYSCALL64_LDR_FINISH_LOAD(ImageBase, ok)`:
     - On `ok != 0`: the slot transitions from `APEX_LDR_STATE_LOADING` to `APEX_LDR_STATE_LOADED` with `DllMainCalled = TRUE` and `RefCount = 1`.
     - On `ok == 0`: the kernel runs `LdrRollbackState` against the pre-load snapshot, unmapping the failed DLL and any newly loaded transitive dependencies, restoring pre-load `RefCount`s, and returning `STATUS_DLL_INIT_FAILED` (`ERROR_DLL_INIT_FAILED = 1114`).
- **Re-entrant loading policy:** Re-entrant `LoadLibraryA` targeting a module currently in `APEX_LDR_STATE_LOADING` is explicitly rejected with `ERROR_DLL_INIT_FAILED` so initialization remains acyclic and rollback stays deterministic.
- **Export resolution (`GetProcAddress`):** Supports name and ordinal (`MAKEINTRESOURCEA`) lookups against `LOADED` (or currently `LOADING`) modules; missing exports return `NULL` with `ERROR_PROC_NOT_FOUND` (`127`).
- **Unload (`FreeLibrary`):** Decrements `RefCount`. When `RefCount` drops from `1` to `0`, `KERNEL32.DLL` invokes `DllMain(hModule, DLL_PROCESS_DETACH, NULL)` in Ring 3 outside kernel locks and finalizes unmapping via `SYSCALL64_LDR_UNLOAD_DLL`. Core `KERNEL32.DLL` remains pinned while active.

## 4. Explicitly Unsupported Behaviors in Milestone 12

- Thread notifications (`DLL_THREAD_ATTACH` / `DLL_THREAD_DETACH`) and `DisableThreadLibraryCalls`.
- PE TLS directory callbacks (`.tls`).
- Lazy `MEM_RESERVE`-only virtual reservations without physical commit, guard pages (`PAGE_GUARD`), or copy-on-write (`PAGE_WRITECOPY`).
- `LoadLibraryExA` search-order flags, `LOAD_LIBRARY_AS_DATAFILE`, and DLL redirection manifests.
- SMP multi-CPU loader contention (as of Milestone 14, uniprocessor AMD64 Ring 3 preemption is active and kernel loader/VMM/PFN/scheduler state is protected by IRQL interrupt-save spinlocks documented in `docs/PREEMPTION_AND_SYNCHRONIZATION_POLICY.md`; SMP remains out of scope).
