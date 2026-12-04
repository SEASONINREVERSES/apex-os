# Auberon-OS AMD64 Preemption & Synchronization Policy (`v0.2.29`)

## 1. Scope (Explicitly Uniprocessor)
Milestone 14 establishes **timer-driven preemptive scheduling on AMD64 under an explicit uniprocessor (UP) kernel model**. Multi-processor (SMP) lock contention, inter-processor interrupts (IPIs), and remote TLB shootdowns are not yet implemented and are not claimed.

## 2. IRQL & Interrupt-Save Locking Rules
- **IRQL Levels:** `PASSIVE_LEVEL (0)` -> `APC_LEVEL (1)` -> `DISPATCH_LEVEL (2)` -> `HIGH_LEVEL (15)` (enforced via `CR8` + `KPCR64.Irql`).
- **Interrupt-Save Spinlocks (`KSPIN_LOCK64`):** Spinlocks alone are never sufficient to prevent same-CPU interrupt re-entry. Every shared kernel lock MUST be acquired via `Ke64AcquireSpinLockIrqSave(lock, DISPATCH_LEVEL, &state)` and released via `Ke64ReleaseSpinLockIrqRestore(lock, &state)`, which:
  1. Saves caller `RFLAGS` and disables interrupts (`cli`) **before** taking the lock.
  2. Raises `CR8` / `KPCR64.Irql` to `DISPATCH_LEVEL` and increments `g_PreemptDisableCount64`.
  3. Acquires the atomic lock word (`__sync_lock_test_and_set`).
  4. On release, clears the lock word, decrements `g_PreemptDisableCount64`, lowers `CR8` to `OldIrql`, and restores the caller's exact `IF` flag (preserving nested critical sections).

## 3. Lock Ordering Hierarchy
To prevent deadlocks, nested acquisition MUST strictly follow:
1. `g_LdrLock64` — Dynamic DLL loader state (`Pe64DynamicLoadDll`, `Pe64DynamicFinishLoadDll`, `Pe64DynamicGetProcAddress`, `Pe64DynamicUnloadDll`). Ring 3 `DllMain` execution ALWAYS occurs strictly **outside** `g_LdrLock64`.
2. `g_VmmLock64` — User virtual memory page-table operations (`Mm64AllocUserRegion`, `Mm64AllocUserRegionAuto`, `Mm64ProtectUserRegion`, `Mm64FreeUserRegion`, `Mm64QueryPteFlags`).
3. `g_PfnLock64` — Physical frame allocator (`Mm64AllocPhysPage`, `Mm64FreePhysPage`, `Mm64GetActivePages`).
4. `g_SchedLock64` — Ring 3 thread table and preemptive dispatch state.

## 4. Safe Scheduling Contexts & Preserved Architectural State
- Hardware PIT IRQ0 (`Vector 32`, `200 Hz`) triggers Ring 3 preemption **only** when:
  - Interrupted context is Ring 3 (`(CS & 3) == 3`),
  - `g_PreemptDisableCount64 == 0`,
  - `KPCR64.Irql < DISPATCH_LEVEL`, and
  - `g_SchedLock64` is unlocked.
- Ticks arriving in Ring 0 (`(CS & 3) == 0`) advance `TickCount` and increment `g_KernelDeferredPreempts64` without mutating the kernel stack.
- Each preemptive switch saves and restores the full AMD64 Ring 3 ABI state:
  - All 15 GPRs (`RAX..R15`), `RIP`, `RSP`, `RFLAGS`, `CS`, `SS` (`KTRAP_FRAME64`),
  - Full 512-byte x87/SSE2/MXCSR state (`fxsave64` / `fxrstor64`),
  - Per-thread user `TEB64` selector base (`IA32_GS_BASE`).

## 5. Verification (`[PREEMPT64]`)
`base/ntdll/preempt64_test.c` runs two Ring 3 threads in a mutual-progress contention loop with **zero voluntary yields or sleeps**, continuously verifying unique 128-bit `XMM0`/`XMM1` SIMD patterns, per-thread `TEB64.UniqueThread`, repeated user/kernel `SYSCALL` transitions, shared-state MM/Loader failure paths, and `0 leaked pages` on exit.
