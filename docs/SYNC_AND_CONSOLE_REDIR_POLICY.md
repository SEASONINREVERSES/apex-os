# Paragon OS — Blocking Synchronization & Complete Console Redirection Policy (Milestone 24 / `v0.3.1-m24`)

## 1. Objective & Scope Boundary
Milestone 24 upgrades Paragon OS AMD64 from busy-polling waits and stdout/stderr-only pipes to:
1. A true kernel-level blocking scheduler with `sti; hlt; cli` idle halt when all remaining active threads are timed-blocked (eliminating Ring 3 `pause` spin loops).
2. Bounded kernel synchronization primitives (**Event**, **Mutex**, **Semaphore**) plus **`WaitForSingleObject`** and **`WaitForMultipleObjects`** (`bWaitAll` and `WaitAny`, finite timeout `dwMilliseconds`, poll `0`, and `INFINITE`).
3. Complete three-stream console redirection (**`stdin`**, **`stdout`**, and **`stderr`**) across `CreateProcessA` (`STARTF_USESTDHANDLES`), `ReadFile(STD_INPUT_HANDLE)`, `GetFileType`, and `MSVCRT.DLL` buffered stdio (`&_iob[0]`, `&_iob[1]`, `&_iob[2]`, `_read(0, ...)`, `_write(1|2, ...)`).

Explicitly **out of scope** for M24 (deferred to later milestones):
- Named cross-process synchronization objects (`lpName != NULL && lpName[0] != '\0'` returns `STATUS_NOT_SUPPORTED` / `ERROR_NOT_SUPPORTED = 50`).
- Inheritable synchronization handles across `CreateProcessA`.
- Named pipes, overlapped/asynchronous I/O, I/O completion ports, and waitable timers.
- SMP / APIC / multi-core lock contention (Paragon OS remains uniprocessor AMD64 with IRQ-masked spinlocks).

---

## 2. Static Bounds & Handle Namespaces

| Namespace / Limit | Constant | Range / Value |
|---|---|---|
| User processes | `MAX_USER_PROCS64` | `4` (slot `0` parent, `1..3` children) |
| User threads (system-wide) | `MAX_USER_THREADS64` | `8` (slot `0` primary, `1..7` workers/children) |
| Anonymous pipes | `APEX64_MAX_PIPES` | `8` (`2,048 B` circular ring buffer each) |
| Pipe read handles | `APEX64_PIPE_RD_BASE` | `0x400 .. 0x407` |
| Pipe write handles | `APEX64_PIPE_WR_BASE` | `0x500 .. 0x507` |
| Worker thread handles | *(base `0x2000`)* | `0x2001 .. 0x2007` |
| Child thread handles | `APEX64_CHILD_THREAD_BASE` | `0x2801 .. 0x2803` |
| Child process handles | `APEX64_CHILD_PROC_BASE` | `0x3001 .. 0x3003` |
| Kernel sync objects | `APEX64_MAX_SYNC_OBJS` | `32` (`APEX64_SYNC_HANDLE_BASE = 0x7000 .. 0x701F`) |
| Max handles per multi-wait | `APEX64_MAX_WAIT_HANDLES` | `8` (`1 .. 8` inclusive) |
| Max recursive mutex depth | `APEX64_MAX_MUTEX_RECURSION` | `0x7FFFFFFF` |
| Waitable std handles | `STD_INPUT_HANDLE` / `STD_OUTPUT_HANDLE` / `STD_ERROR_HANDLE` | **Not waitable** (`ERROR_INVALID_HANDLE`) |

All sync slots belong strictly to their creating process (`OwnerProcIdx` + 32-bit `SyncHandleMask`). Exhausting `APEX64_MAX_SYNC_OBJS` fails cleanly with `STATUS_NO_MEMORY` (`ERROR_NOT_ENOUGH_MEMORY = 8`).

---

## 3. SSDT64 Syscalls & Process Telemetry Keys

| Ordinal | Name | Arguments |
|---|---|---|
| `0x001F` | `SYSCALL64_SYNC_CREATE` | `(type, arg0, arg1, out_handle_ptr)` |
| `0x0020` | `SYSCALL64_SYNC_OP` | `(handle, op, arg0, out_prev_ptr)` |
| `0x0021` | `SYSCALL64_WAIT_OBJECTS` | `(handles_ptr, count, flags_waitall, timeout_ms)` |
| `0x0022` | `SYSCALL64_SLEEP` | `(timeout_ms, 0, 0, 0)` |

New `SYSCALL64_QUERY_PROC_INFO` (`0x001D`) keys:
- `APEX64_PROC_INFO_ACTIVE_SYNC (9)` — live allocated kernel sync objects across all slots.
- `APEX64_PROC_INFO_BLOCK_SWITCH (10)` — voluntary blocking / cooperative yield context switches.
- `APEX64_PROC_INFO_IDLE_HLT (11)` — count of kernel `sti; hlt; cli` idle halt wakeups.
- `APEX64_PROC_INFO_STD_FLAGS (12)` — bitmask of redirected std pipes for calling process (`bit 0 = stdin`, `bit 1 = stdout`, `bit 2 = stderr`).

---

## 4. Locking Order, Blocking Scheduler & Fairness

1. **Strict lock hierarchy:** `g_PipeLock64` (outer) -> `g_SchedLock64` (inner). Both acquire with `cli` and raise IRQL to `DISPATCH_LEVEL`. Code holding `g_SchedLock64` must **never** acquire `g_PipeLock64`.
2. **Thread states (`THR64_STATE`):**
   - `THR64_READY` — eligible for IRQ0 preemptive round-robin and voluntary scheduling.
   - `THR64_BLOCKED_SYNC` — waiting in `SYSCALL64_WAIT_OBJECTS` (optional finite `WakeTick`).
   - `THR64_BLOCKED_SLEEP` — sleeping in `SYSCALL64_SLEEP` until `TickCount >= WakeTick`.
   - `THR64_BLOCKED_PIPE_RD` — waiting for buffered data or writer EOF on `WaitPipeIdx`.
   - `THR64_BLOCKED_PIPE_WR` — waiting for free ring space or broken-reader on `WaitPipeIdx`.
3. **Full trap-frame capture on `SYSCALL`:** `KiSystemCall64Entry` pushes a full 176-byte `KTRAP_FRAME64` matching `isr64_common`. Blocking snapshots `*frame` + `fxsave64` without leaking kernel stack frames (`KiResumeUserTrapFrame64` exits via `iretq`; next `SYSCALL` reloads `%rsp` from `%gs:0x20`).
   - **Sync / Sleep wake:** `TrapFrame.Rip` stays at the instruction after `syscall`; final return `NTSTATUS` is written directly into `TrapFrame.Rax` at wake time.
   - **Pipe wake:** Before acquiring `g_PipeLock64`, the kernel safely probes the two bytes at `frame->Rip - 2`. If they equal `0x0F 0x05` (`syscall`), blocking rewinds `TrapFrame.Rip -= 2` so wakeup transparently re-executes the `syscall` with original arguments intact (fallback to returning `STATUS_PENDING` only if opcode verification fails). `BlockWriteCount` / `BlockReadCount` still increment on every full/empty wait event so backpressure telemetry remains exact.
4. **FIFO wakeup fairness:** Each blocking sync wait receives a monotonically increasing `WaitSeq`. `ps64_wake_sync_waiters_locked()` repeatedly wakes the eligible waiter with the smallest `WaitSeq` until no further waiter can be satisfied. Ready-queue dispatch selects round-robin starting at `(cur + 1) % MAX_USER_THREADS64`.
5. **Timer conversion:** `Hal64InitPicAndPit(hz)` records `g_PitHz64` (`100 Hz` early boot, `200 Hz` post-M14/graphical server). `ms -> ticks` computes `(ms * g_PitHz64 + 999) / 1000`, clamped to a minimum of `1` tick for any `ms > 0`. `ms == 0` in `Sleep(0)` / `SwitchToThread()` performs an immediate cooperative yield to the next `THR64_READY` thread if one exists, or returns immediately otherwise.
6. **Idle halt (`sti; hlt; cli`):** When no thread is `THR64_READY` and at least one active non-exited thread has `HasTimeout == TRUE`, the kernel releases `g_SchedLock64`, lowers IRQL to `PASSIVE_LEVEL`, executes atomic `sti; hlt; cli`, increments `g_IdleHltCount64`, re-acquires `g_SchedLock64`, wakes expired timers, and re-evaluates.
7. **Deadlock rejection (no silent hang):** If a thread attempts an infinite wait (`HasTimeout == FALSE`) while zero other active non-exited threads are `THR64_READY` or hold a finite timeout, the syscall immediately rejects with **`STATUS_POSSIBLE_DEADLOCK` (`0xC0000194`)** -> Win32 **`ERROR_POSSIBLE_DEADLOCK` (`1131`)**. Likewise, if the last runnable/timed thread exits while another thread remains infinitely blocked, the kernel wakes a blocked thread with `STATUS_POSSIBLE_DEADLOCK` instead of hanging.

---

## 5. Synchronization Object Semantics & Failure Contracts

### 5.1 Event (`CreateEventA`, `SetEvent`, `ResetEvent`)
- **Manual-reset:** Stays signaled across waits until `ResetEvent`. `SetEvent` broadcasts to all satisfied waiters in FIFO `WaitSeq` order.
- **Auto-reset:** Satisfying one waiter atomically resets `Signaled = FALSE`. If `SetEvent` wakes a waiter immediately, `Signaled` returns to `FALSE`; otherwise it remains `TRUE` until the next wait.

### 5.2 Mutex (`CreateMutexA`, `ReleaseMutex`)
- Ownership is tracked by `(OwnerProcIdx, OwnerTid)` plus `Recursion` count.
- Re-acquiring a mutex already owned by the calling thread succeeds immediately and increments `Recursion` (capped at `0x7FFFFFFF`).
- Calling `ReleaseMutex` from a non-owner thread (or on an unowned mutex) fails with **`STATUS_MUTANT_NOT_OWNED` (`0xC0000046`)** -> Win32 **`ERROR_NOT_OWNER` (`288`)**.
- **Abandoned mutex:** If an owning thread exits (`ExitThread` or `TerminateProcess` / fault termination) while holding a mutex, the kernel clears ownership (`OwnerTid = 0`, `Recursion = 0`), sets `Abandoned = TRUE`, and wakes the next FIFO waiter with **`STATUS_ABANDONED_WAIT_0 + index` (`0x80 + index`)**. The acquiring waiter becomes the new owner (`Recursion = 1`, `Abandoned = FALSE`).

### 5.3 Semaphore (`CreateSemaphoreA`, `ReleaseSemaphore`)
- `CreateSemaphoreA` rejects `lMaximumCount <= 0`, `lInitialCount < 0`, or `lInitialCount > lMaximumCount` with `ERROR_INVALID_PARAMETER (87)`.
- Wait succeeds when `Count > 0` and atomically decrements `Count--`.
- `ReleaseSemaphore` rejects `lReleaseCount <= 0` with `ERROR_INVALID_PARAMETER (87)`. If `(int64_t)Count + (int64_t)lReleaseCount > (int64_t)MaxCount`, it fails with **`STATUS_SEMAPHORE_LIMIT_EXCEEDED` (`0xC0000047`)** -> Win32 **`ERROR_TOO_MANY_POSTS` (`298`)** without mutating `Count`.

### 5.4 `WaitForMultipleObjects` & Handle Closing
- `nCount == 0`, `nCount > 8`, or `lpHandles == NULL` fails with `WAIT_FAILED` / `ERROR_INVALID_PARAMETER (87)`.
- `bWaitAll == TRUE` rejects **duplicate handles** in `lpHandles` with `WAIT_FAILED` / `ERROR_INVALID_PARAMETER (87)`.
- **`bWaitAll == TRUE` atomicity:** Pass 1 validates every handle and checks all objects are signaled without mutating state. Pass 2 acquires every object only if Pass 1 succeeded for all `nCount` handles. If any acquired mutex was abandoned, returns `WAIT_ABANDONED_0` (`0x80`); otherwise `WAIT_OBJECT_0` (`0`).
- **Closing a waited handle:** `CloseHandle` on an in-use sync object wakes any thread waiting on that handle with `STATUS_INVALID_HANDLE` (`WAIT_FAILED` / `ERROR_INVALID_HANDLE = 6`) before releasing the slot.
- **Worker thread handles:** Remain `Active && Exited` (signaled for repeated waits) until `CloseHandle` frees the worker's user stack and TEB. Detached worker threads closed before exit are reaped automatically on the next `CreateThread` or process teardown.

---

## 6. Console Redirection, Handle Inheritance & EOF Rules

1. **Inheritance:** Anonymous pipes created with `SECURITY_ATTRIBUTES.bInheritHandle = TRUE` are inheritable until cleared with `SetHandleInformation(h, HANDLE_FLAG_INHERIT, 0)`. When `CreateProcessA` is invoked with `bInheritHandles = TRUE`, only parent pipe handles without the non-inherit flag are duplicated into the child with incremented kernel `Readers`/`Writers` reference counts.
2. **Wrong-direction and uninherited handle rejection (`STARTF_USESTDHANDLES`):**
   - `hStdInput` accepts only an inheritable **pipe read** handle (`0x400..0x407`), `STD_INPUT_HANDLE` (`0xFFFFFFF6` / `0`), `NULL`, or `INVALID_HANDLE_VALUE`. Passing a pipe write handle (`0x500..0x507`), a non-inheritable pipe read handle, or an arbitrary handle fails with `ERROR_INVALID_HANDLE (6)`.
   - `hStdOutput` and `hStdError` accept only inheritable **pipe write** handles (`0x500..0x507`), their respective std pseudo-handles, `NULL`, or `INVALID_HANDLE_VALUE`. Passing a pipe read handle fails with `ERROR_INVALID_HANDLE (6)`.
   - Partial `CreateProcessA` failure rolls back before incrementing any pipe refcounts.
3. **Unredirected `stdin`:** `ReadFile(STD_INPUT_HANDLE, ...)` when `StdInPipe < 0` writes `*lpNumberOfBytesRead = 0` and returns `TRUE` (clean non-blocking EOF rather than hanging headless execution).
4. **Redirected `stdin` / `stdout` / `stderr`:**
   - `GetFileType` queries `APEX64_PROC_INFO_STD_FLAGS` and returns `FILE_TYPE_PIPE (3)` for any redirected std handle and `FILE_TYPE_CHAR (2)` for unredirected console handles.
   - Closing the final writer end of a pipe immediately wakes blocked `THR64_BLOCKED_PIPE_RD` waiters; after all buffered bytes are drained, `ReadFile` fails with `ERROR_BROKEN_PIPE (109)` and `MSVCRT.DLL` `fgetc`/`fread`/`_read(0, ...)` report clean **EOF** (`EOF` / `0`, `feof(stdin) == 1`, **`ferror(stdin) == 0`**).
   - Closing the final reader end of a pipe immediately wakes blocked `THR64_BLOCKED_PIPE_WR` waiters; subsequent `WriteFile`/`WriteConsoleA` fail with `ERROR_BROKEN_PIPE (109)`.
   - `MSVCRT.DLL` routes `stdout` (`&_iob[1]`, `fd == 1`) with `a3 = 0` and `stderr` (`&_iob[2]`, `fd == 2`, `perror`) with `a3 = 1` so `stdout` and `stderr` pipes remain strictly isolated.
