# Child Processes & Anonymous Pipes Policy (Milestone 19 — v0.2.36)

This document defines the dual-CR3 process isolation model, kernel anonymous pipe semantics, handle inheritance rules, frame-reclamation guarantees, and error paths implemented for **Auberon-OS** (`amd64` only) in Milestone 19.

## 1. Bounded Scope & Limits
- **Architecture scope:** `amd64` only (uniprocessor PIT IRQ0 preemptive scheduling); `i386` preserves its verified PAE/NX protection-policy and fallback boot checks.
- **Process & thread slots:** Up to `4` concurrent Ring 3 processes (`MAX_USER_PROCS64 = 4`: slot `0` = root process, slots `1..3` = child processes) and up to `8` concurrent Ring 3 threads (`MAX_USER_THREADS64 = 8`).
- **Per-process isolation:** Each process owns a distinct 4-level PML4 address space (`CR3`), isolated lower-half user mappings (`PML4[0..255]`), private `PEB64` (`0x7FFE0000`), private `TEB64` (`0x7FFDF000`, `UniqueProcess` at `GS:[0x40]`), isolated 32 KiB child stack, per-process `FileHandles[16]`, per-process `CmdLine[256]`, and per-process dynamic-loader module table (`LdrSaveModuleTable` / `LdrRestoreModuleTable`). Upper-half kernel mappings (`PML4[256..511]`) are shared across all processes.
- **Anonymous pipes:** Up to `8` concurrent kernel pipes (`APEX64_MAX_PIPES = 8`), each backed by a deterministic `2,048`-byte ring buffer (`APEX64_PIPE_BUF_SIZE = 2048`) guarded by `g_PipeLock64` (all user-buffer `ProbeForRead`/`ProbeForWrite` copies occur outside `g_PipeLock64` under kernel SEH).
- **Explicit non-goals (out of scope for M19):** Named pipes, overlapped/asynchronous Win32 I/O, redirected stdin pipes, job objects, shell pipeline parsing, and SMP TLB shootdown.

## 2. Disjoint 64-Bit Handle Namespaces
| Handle Range | Object Type | `GetFileType()` |
| :--- | :--- | :--- |
| `0x100..0x10F` | FAT32 disk file handle (`APEX64_FILE_HANDLE_BASE`) | `1` (`FILE_TYPE_DISK`) |
| `0x400..0x407` | Anonymous pipe read end (`APEX64_PIPE_RD_BASE`) | `3` (`FILE_TYPE_PIPE`) |
| `0x500..0x507` | Anonymous pipe write end (`APEX64_PIPE_WR_BASE`) | `3` (`FILE_TYPE_PIPE`) |
| `0x2001..0x2007` | In-process worker thread (`CreateThread`) | `0` |
| `0x2801..0x2803` | Child primary thread handle (`APEX64_CHILD_THREAD_BASE`) | `0` |
| `0x3001..0x3003` | Child process handle (`APEX64_CHILD_PROC_BASE`) | `0` |

## 3. Win32 Surface, Inheritance & Preemptive Pipe Semantics
- **New `KERNEL32.DLL` exports:** `CreatePipe`, `SetHandleInformation`, `CreateProcessA`, `GetExitCodeProcess` (plus `GetCurrentProcessId` reading `TEB64.UniqueProcess`, `GetFileType` returning `FILE_TYPE_PIPE`, and `WaitForSingleObject` supporting child process/thread handles and `WAIT_TIMEOUT` when `dwMilliseconds == 0`).
- **Handle inheritance:** `CreatePipe` marks both ends inheritable only when `lpPipeAttributes != NULL && lpPipeAttributes->bInheritHandle != 0`. `SetHandleInformation(h, HANDLE_FLAG_INHERIT, 0)` clears inheritance (e.g., on the parent read end). `CreateProcessA` with `bInheritHandles = TRUE` and `STARTF_USESTDHANDLES` validates that any pipe write handle assigned to `hStdOutput` or `hStdError` is owned by the parent and marked inheritable, otherwise fails cleanly with `ERROR_INVALID_HANDLE` (`6`).
- **Preemptive blocking & Ring 3 backoff:**
  - `ReadFile` on an empty pipe with `Writers > 0` increments `BlockReadCount` and returns `STATUS_PENDING`; `KERNEL32.DLL` spins in Ring 3 (`8,192` `pause` iterations with `IF=1`) so PIT IRQ0 preempts cleanly into the child process.
  - `WriteFile` / `WriteConsoleA` / `MSVCRT` `crt_write_stdout` on a full pipe (`2,048` bytes) with `Readers > 0` increments `BlockWriteCount` and returns `STATUS_PENDING`, backing off in Ring 3 until the parent drains bytes.
  - When the child exits (`ExitProcess`, last-thread `ExitThread`, or Ring 3 exception), the kernel releases the child's pipe handles immediately; once `Writers == 0` and buffered bytes are drained, `ReadFile` returns `0` with `*lpNumberOfBytesRead = 0` and `GetLastError() == ERROR_BROKEN_PIPE` (`109`). Writing to a pipe with `Readers == 0` returns `ERROR_BROKEN_PIPE` (`109`).
- **Executable loading & rollback:** `SYSCALL64_CREATE_PROCESS` reads the executable from FAT32 before allocating `child_cr3` or process/thread slots. A missing image returns `STATUS_OBJECT_NAME_NOT_FOUND` -> `ERROR_FILE_NOT_FOUND` (`2`) with zero allocations. Any load/map/copy-out failure restores the parent's loader table and `CR3`, destroys `child_cr3`, and releases reserved slots before incrementing pipe refcounts.

## 4. PFN Frame Reclamation & Dual-CR3 Context Switching
- `KiTrapHandler64` (IRQ0), `SYSCALL64_EXIT_THREAD`, and child `Ps64TerminateCurrentNative` reload `%cr3` whenever `next.Cr3Phys != cur.Cr3Phys` (incrementing `g_CrossCr3Switches64`), preserving 512-byte `FXSAVE`/`FXRSTOR` state and `IA32_GS_BASE` / `IA32_KERNEL_GS_BASE` (`TEB64`).
- Child `CR3` teardown (`Mm64DestroyAddressSpace`) runs **after** switching `%cr3` off the exiting child, immediately once `Exited && !ProcHandleOpen` (typically on `CloseHandle(pi.hProcess)` after `WaitForSingleObject`), plus a safety sweep when the root process exits.

## 5. Verification (`EXTM19.EXE` + `EXTM19C.EXE`)
1. **Dual-CR3 isolation (`--iso`):** Distinct `CR3` and PID; parent-only VA `0x131000000` unmapped in child (`VirtualQuery == 0`); same-VA `0x130000000` zeroed in child, overwritten with `0xDEADBEEF19000002`, leaving parent's `0xCAFEBABE19000001` untouched.
2. **Argument passing & stdout capture (`--echo`):** First-token exe resolution (`lpApplicationName == NULL`) and exact redirected output with `ERROR_BROKEN_PIPE` EOF.
3. **Payload > `pipe_buffer` (`--stream 12288`):** `12,288` bytes (`6×` the `2,048`-byte pipe buffer) verified byte-for-byte with `blk_wr >= 1` and `xcr3_sw >= 2`.
4. **Exit status & error paths:** Nonzero exit code `42` retrieved via `GetExitCodeProcess`; double-close returns `ERROR_INVALID_HANDLE` (`6`); missing exe returns `ERROR_FILE_NOT_FOUND` (`2`); non-inheritable pipe rejected with `ERROR_INVALID_HANDLE` (`6`).
5. **PFN reclamation baseline:** `3×` repeated child launches and all error paths verify `0` leaked physical frames (`Mm64GetActivePages()` before vs. after).
