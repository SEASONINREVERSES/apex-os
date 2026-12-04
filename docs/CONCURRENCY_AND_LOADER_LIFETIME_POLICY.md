# Auberon-OS Concurrency & Dynamic Loader Lifetime Policy (Milestone 17, v0.2.33)

## 1. Scope & Non-Goals

- **Scope:** Uniprocessor `amd64` Ring 3 preemptive multithreading (PIT IRQ0 at `200 Hz`, `CreateThread` / `WaitForSingleObject` / `ExitThread`), user-mode heap synchronization (`KERNEL32.DLL`), and dynamic DLL loader state-machine concurrency (`LoadLibraryA` / `GetProcAddress` / `FreeLibrary`).
- **Non-Goals:**
  - **SMP / multicore safety is NOT claimed.** Kernel spinlocks remain uniprocessor interrupt-save (`cli` + `DISPATCH_LEVEL`), and Ring 0 interrupts defer rescheduling until return to Ring 3.
  - **`i386` parity is NOT claimed** for dynamic memory, runtime DLL loading, or Ring 3 multithreading.
  - **Full Windows loader lock semantics** (TLS callbacks, `DLL_THREAD_ATTACH`/`DLL_THREAD_DETACH` notifications, or re-entrant `LoadLibraryA` cycles) remain outside scope.

## 2. Process Heap & Critical Section Synchronization Rules

1. **Recursive `CRITICAL_SECTION`:** `InitializeCriticalSection`, `EnterCriticalSection`, `LeaveCriticalSection`, and `DeleteCriticalSection` in `KERNEL32.DLL` implement a real user-mode recursive lock (`Lock`, `OwnerTid`, `RecursionCount`) using atomic `__sync_lock_test_and_set`/`__sync_lock_release` + `pause`, keyed on `GetCurrentThreadId()` (`TEB64` at `%gs:0x48`).
2. **Lazy Process Heap Creation:** `GetProcessHeap()` serializes first-time arena allocation via `K32_PROC_STATE.ProcHeapInitLock` in `PEB64 + 0x200` so concurrent callers always receive the same `HANDLE`.
3. **Virtual Memory Region Table:** `VirtualAlloc` and `VirtualFree` serialize updates to `K32_PROC_STATE.VmRegions[]` via `K32_PROC_STATE.VmLock`.
4. **Per-Heap Serialization:** Every `K32_HEAP_HEADER` carries an embedded `volatile uint32_t Lock`. `HeapAlloc`, `HeapReAlloc`, `HeapFree`, and `HeapDestroy` acquire `hdr->Lock` across free-list traversal, block splitting, coalescing, and magic invalidation. `HeapReAlloc` executes allocate-copy-free under a single lock acquisition using internal locked helpers to avoid deadlock or torn intermediate state.

## 3. Dynamic Loader State Machine & Lifetime Rules

Loaded modules transition through four explicit states (`APEX_LDR_MOD_STATE`):

`FREE` -> `LOADING` -> `LOADED` -> `UNLOADING` -> `FREE`

### 3.1 `LOADING` State (Ring 3 `DllMain(DLL_PROCESS_ATTACH)` Active)
- Each `LOADING` slot records `OwnerTid` (the initializing thread) and a monotonic `TxId` (transaction ID shared by the primary DLL and any transitive dependencies newly loaded for it).
- **Concurrent `LoadLibraryA` on the same DLL from another thread:** Kernel returns `STATUS_PENDING` (`0x00000103`). Ring 3 `LoadLibraryA` pauses and retries until the owning thread commits (`LOADED`) or rolls back (`FREE`). Once committed, the waiting thread increments `RefCount` (`1 -> 2`), receives the same `HMODULE`, and skips `DllMain` (`NeedsDllMain = 0`).
- **Re-entrant `LoadLibraryA` on the same DLL from the owning thread inside `DllMain`:** Rejected immediately with `STATUS_DLL_INIT_FAILED` (`ERROR_DLL_INIT_FAILED = 1114`).
- **Interleaved `DllMain` failure rollback:** If `DllMain(DLL_PROCESS_ATTACH)` returns `FALSE`, `LdrRollbackTransaction(tx_id, ...)` evicts and unmaps **only** the module slot(s) tagged with `tx_id`. Unrelated modules loaded concurrently by other threads (under different `TxId` values) remain `LOADED` and usable.
- **`GetProcAddress` while `LOADING`:** Permitted only for `OwnerTid`; rejected with `STATUS_INVALID_HANDLE` for other threads until `LOADED`.
- **`FreeLibrary` while `LOADING`:** Rejected with `STATUS_INVALID_HANDLE`.

### 3.2 `UNLOADING` State (Ring 3 `DllMain(DLL_PROCESS_DETACH)` Active)
- When `FreeLibrary` drops the final reference (`RefCount == 1`) on a non-pinned module, phase 1 atomically transitions `LOADED -> UNLOADING` (`RefCount = 0`) under `g_LdrLock64` **before** Ring 3 invokes `DllMain(DLL_PROCESS_DETACH)`.
- **`GetProcAddress` while `UNLOADING`:** Rejected immediately with `STATUS_INVALID_HANDLE` (`ERROR_INVALID_HANDLE = 6`).
- **Second `FreeLibrary` while `UNLOADING`:** Rejected immediately with `STATUS_INVALID_HANDLE` (prevents double-detach and double-unmap).
- **Concurrent `LoadLibraryA` while `UNLOADING`:** Kernel returns `STATUS_PENDING` until phase 2 finishes unmapping (`UNLOADING -> FREE`), after which a fresh load proceeds cleanly.
- **Caller lifetime contract:** Callers must not invoke previously resolved function pointers after dropping their reference via `FreeLibrary`.

## 4. Verification Coverage (`EXTM17.EXE`)

`apps/ext_compat/ext_m17.c` (+ `EXTM17A.DLL`, `EXTM17F.DLL`, `EXTMOD.DLL`) runs in Ring 3 under timer-driven preemption and deterministically coordinates interleavings via a shared rendezvous page:
1. Two-thread preemptive `HeapAlloc`/`HeapReAlloc`/`HeapFree` stress (distinct allocations with non-overlap tracking + producer/consumer shared buffer handoff).
2. Coordinated same-DLL concurrent `LoadLibraryA("EXTM17A.DLL")` verifying `hA == hB`, single `DllMain(DLL_PROCESS_ATTACH)`, and `RefCount` decrement/detach behavior.
3. Interleaved `EXTM17F.DLL` `DllMain` failure vs concurrent `EXTMOD.DLL` load verifying `EXTMOD.DLL` remains callable after `EXTM17F.DLL` rolls back.
4. Coordinated unload-versus-lookup on `EXTM17A.DLL` verifying `GetProcAddress` and duplicate `FreeLibrary` fail with `ERROR_INVALID_HANDLE` during `UNLOADING`.
5. Host-verified `0 leaked pages` and `0 stale modules` after `EXTM17.EXE` exits.

- **Same-thread recursion during `UNLOADING` (v0.2.34):** `LdrBeginModuleUnload` records the unloading thread's `OwnerTid`; if that same thread recursively calls `LoadLibraryA` for the unloading module inside `DllMain(DLL_PROCESS_DETACH)`, the kernel immediately returns `STATUS_DLL_INIT_FAILED` instead of spinning on `STATUS_PENDING`.
