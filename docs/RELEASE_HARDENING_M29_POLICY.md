# Paragon OS Milestone 29 Release Hardening Policy (`v0.4.0-rc1` — Verified Green)

> **Verified CI Evidence:** Commit `1a9725d` ([CI Run #91](https://github.com/SEASONINREVERSES/paragon-os/actions/runs/47635646610) / [job](https://github.com/SEASONINREVERSES/paragon-os/actions/runs/47635646610/job/146038055725)) — **`28` passed, `2` skipped, `0` failed** (`3m 35s` job / `3m 40s` workflow):
> - `[M29_PASS] sentinel=64:978576E4 missing=6 utils=6 pipes=4 bounds=24 leak_rc=7 fault_rc=C0000005 cycles=5/5 leaks=0`
> - `[M29_PERSIST] PASS sentinel=64:978576E4 temps_absent=7/7 leaks=0`
> - `[M29_FSCK] PASS (75 files, 457/3828 clusters)` and `[M29_ORACLE] PASS: C:\M29\SENTINEL.TXT verified (64B:978576E4, 7/7 temps absent)`
> - `[M29_HARNESS_SELF_TEST] PASS (6/6)` and `[HARNESS_SELF_TEST_M29] PASS (10/10)`

This policy documents every negative-path, pointer-boundary, isolation, resource-reclamation, and repeated-lifecycle test added in **Milestone 29 (`v0.4.0`)**, its exact expected return value and Win32 error code, its verification oracle, and the behaviors explicitly outside the supported `v0.4.0` contract.

## 1. Execution Model & Disk Isolation

- **Serial trigger commands (`base/ntos/init/main64.c`):**
  - `extm29` — executes `\APEX\EXTM29.EXE` after `Win32kInitialize()` has completed, snapshots kernel GDI (`windows`, `brushes`, `dcs`, `bitmaps`, `rgns`), object (`files`, `finds`, `pipes`, `procs`, `sync`), and user physical-page counters before and after execution, and fails boot health (`g_BootAllTestsPass64 = FALSE`) on any non-zero delta or non-zero exit code.
  - `extm29-persist` — executes `\APEX\EXTM29.EXE --verify-persist` on a cold second boot against the mutated FAT32 disk image.
- **Why standalone dual-boot (`tools/run_m29_hardening.py`):** Runs on a fresh copy of `build/amd64/apex_disk64.img` separate from M20/M21/M23/M26/M28, ensuring `win32k` is fully initialized before GUI/GDI hardening and keeping the M28 desktop acceptance disk layout unchanged (`77 files, 450/3828 clusters`).
- **Sentinel file integrity guard:** Before Group 1, `\APEX\EXTM29.EXE` creates `C:\M29\SENTINEL.TXT` (`64 B`, exact IEEE CRC-32 **`0x978576E4`**) and verifies its length and CRC-32 after **every single group** (`G1`–`G6`), across every lifecycle iteration (`5x`), on cold **Boot 2**, and independently on the host via `mcopy`.
- **Zero new DLL exports:** Both `EXTM29.EXE` and `EXTM29L.EXE` resolve strictly against the existing **`331`** unique exports across `KERNEL32.DLL` (`108`), `MSVCRT.DLL` (`159`), `USER32.DLL` (`42`), and `GDI32.DLL` (`22`). Audited by `tools/check_pe64_imports.py` (`15` images total).

## 2. Standardized User-Pointer Boundary Contract (`v0.4.0-rc1`)

Nine Ring 3 path wrappers in `base/subsys/kernel32_pe64.c` (`CreateFileA`, `GetFileAttributesA`, `CreateDirectoryA`, `RemoveDirectoryA`, `DeleteFileA`, `MoveFileExA`, `FindFirstFileA`, `SetCurrentDirectoryA`, `GetFullPathNameA`) removed early Ring 3 `lpPath[0] == '\0'` dereferences while retaining `!lpPath` checks. Non-NULL pointers now enter the kernel where `APEX_TRY` + `copy_user_cstr64` / `ProbeForRead` / `ProbeForWrite` catch `#PF` and `#GP` cleanly without crashing the calling Ring 3 process:

| Input Pointer Class | Example | Kernel `NTSTATUS` | Win32 `GetLastError()` |
| :--- | :--- | :--- | :--- |
| `NULL` pointer | `NULL` (`0x0`) | `STATUS_INVALID_PARAMETER` (`0xC000000D`) | **`ERROR_INVALID_PARAMETER` (`87`)** |
| Empty string path | `""` | `STATUS_INVALID_PARAMETER` (`0xC000000D`) | **`ERROR_INVALID_PARAMETER` (`87`)** |
| Kernel text VA | `0xFFFFFFFF80000000` | `STATUS_ACCESS_VIOLATION` (`0xC0000005`) | **`ERROR_NOACCESS` (`998`)** |
| Direct physical-map VA | `0xFFFF800000000000` | `STATUS_ACCESS_VIOLATION` (`0xC0000005`) | **`ERROR_NOACCESS` (`998`)** |
| Unmapped low user VA | `0x0000000000001000` | `STATUS_ACCESS_VIOLATION` (`0xC0000005`) | **`ERROR_NOACCESS` (`998`)** |

## 3. Repeatable Test Case Catalog & Expected Results

### Group 1 — Missing Input Files & Unavailable Child Executables (`[M29_MISSING] cases=6/6 leaks=0`)

| # | API / Operation | Input | Expected Return | Expected Error |
| ---: | :--- | :--- | :--- | :--- |
| 1 | `CreateFileA` (`OPEN_EXISTING`) | `\M29\NOFILE.TXT` | `INVALID_HANDLE_VALUE` | `ERROR_FILE_NOT_FOUND` (`2`) |
| 2 | `CreateFileA` (`OPEN_EXISTING`) | `\NODIR\NOFILE.TXT` | `INVALID_HANDLE_VALUE` | `ERROR_PATH_NOT_FOUND` (`3`) |
| 3 | `GetFileAttributesA` | `\M29\NOFILE.TXT` | `INVALID_FILE_ATTRIBUTES` | `ERROR_FILE_NOT_FOUND` (`2`) |
| 4 | `DeleteFileA` | `\M29\NOFILE.TXT` | `0` (`FALSE`) | `ERROR_FILE_NOT_FOUND` (`2`) |
| 5 | `CreateProcessA` | `\APEX\NOEXIST.EXE` | `0` (`FALSE`) | `ERROR_FILE_NOT_FOUND` (`2`) |
| 6 | `CreateProcessA` | `\M29\NOEXIST.EXE` | `0` (`FALSE`) | `ERROR_FILE_NOT_FOUND` (`2`) |

### Group 2 — Invalid Arguments & Malformed Inputs to Pinned Upstream Utilities (`[M29_UTILS] cases=6/6`)

All 3 pinned unmodified utilities (`MD2HTML.EXE`, `MINIGZIP.EXE`, `XXD.EXE`) are launched with redirected `stdout`/`stderr` pipes; every case must return a **non-zero exit code** and emit **non-empty `stderr` diagnostics** with `0` leaked handles/pages:

| # | Utility | Command Line | Expected Result |
| ---: | :--- | :--- | :--- |
| 1 | `MD2HTML.EXE` (`md4c v0.6.0`) | `MD2HTML.EXE --no-such-flag` | `exit_code != 0`, `stderr_len > 0` |
| 2 | `MD2HTML.EXE` (`md4c v0.6.0`) | `MD2HTML.EXE \M29\NOINPUT.MD` | `exit_code != 0`, `stderr_len > 0` |
| 3 | `MINIGZIP.EXE` (`zlib v1.3.2`) | `MINIGZIP.EXE -d -c \APEX\M27BAD.GZ` | `exit_code != 0`, `stderr_len > 0` |
| 4 | `MINIGZIP.EXE` (`zlib v1.3.2`) | `MINIGZIP.EXE \M29\NOFILE.GZ` | `exit_code != 0`, `stderr_len > 0` |
| 5 | `XXD.EXE` (`vim v9.1.1616`) | `XXD.EXE \M29\NOFILE.BIN` | `exit_code != 0`, `stderr_len > 0` |
| 6 | `XXD.EXE` (`vim v9.1.1616`) | `XXD.EXE -Z` | `exit_code != 0`, `stderr_len > 0` |

### Group 3 — Pipe Closure, EOF, Zero-Byte I/O & Closed-Handle Errors (`[M29_PIPES] cases=4/4 eof=OK broken=109 leaks=0`)

| # | Scenario | Expected Result |
| ---: | :--- | :--- |
| 1 | Write `"M29PIPE"` (`7 B`), close write end, read data, read again | First read `7 B` exact; second read fails (`FALSE`) with `0 B` and **`ERROR_BROKEN_PIPE` (`109`)** (Win32 anonymous-pipe EOF) |
| 2 | `WriteFile` to closed write end & `ReadFile` from closed read end | Both fail (`FALSE`) with `ERROR_INVALID_HANDLE` (`6`) |
| 3 | Close read end of pipe, then `WriteFile` `"FAIL"` (`4 B`) | Fails (`FALSE`) with **`ERROR_BROKEN_PIPE` (`109`)** |
| 4 | Zero-byte `WriteFile(..., 0)` and `ReadFile(..., 0)` on open pipe | Both succeed (`TRUE`) with `bytes_transferred = 0` |

### Group 4 — Invalid Handles, User Pointers, Strict W^X & Unsupported APIs (`[M29_BOUNDS] checks=24 wx=OK unsup=50 leaks=0`)

- **12 invalid-handle checks (4a):** `CloseHandle(NULL)`, `CloseHandle(INVALID_HANDLE_VALUE)`, `CloseHandle(0xDEAD1234)`, `ReadFile(bogus)`, `WriteFile(bogus)`, `SetEvent`/`ResetEvent`/`ReleaseMutex`/`ReleaseSemaphore(bogus)`, `WaitForSingleObject(bogus, 0)` (`WAIT_FAILED` / `6`), `GetExitCodeProcess(bogus)`, `FindNextFileA`/`FindClose(bogus)`, `DestroyWindow(bogus)` (`ERROR_INVALID_WINDOW_HANDLE = 1400`), `DeleteObject`/`DeleteDC(bogus)`, and double-close of a valid `Event` handle (`ERROR_INVALID_HANDLE = 6`).
- **12 pointer, W^X, syscall & unsupported checks (4b):** `CreateFileA` with `NULL`/`""` (`87`) and kernel text / direct-map / unmapped VA (`998`); `GetFileAttributesA` with `NULL` (`87`) and bad VAs (`998`); `ReadFile` with `NULL` (`87`) and bad VAs (`998`) confirming file offset stays at `0` (`"APEX"` read afterward); `WriteFile` on FAT32 file & pipe with `NULL` (`87`) and bad VAs (`998`); `CreateProcessA` (`NULL` `STARTUPINFOA` `87`, bad `lpAppName`/`lpCmdLine` `998`), `CreatePipe(NULL, ...)` (`87`), `WaitForMultipleObjects` (`nCount=0`, `nCount=9`, `NULL` array -> `87`); `VirtualAlloc` & `VirtualProtect` rejecting `PAGE_EXECUTE_READWRITE` (W^X); `CreateEventA(..., "Global\\M29UNSUP")` returning `ERROR_NOT_SUPPORTED` (`50`); `USER32` `GetClientRect` rejecting `NULL` / kernel / unmapped `RECT*`; and direct raw syscalls (`SYSCALL64_OPEN_FILE`, `SYSCALL64_QUERY_PROC_INFO`, `SYSCALL64_GDI_QUERY_STATS`) rejecting kernel/unmapped output pointers with negative `NTSTATUS`.

### Group 5 — Open-Resource Exit & Faulting Child Isolation (`[M29_RECLAIM] leak_rc=7 fault_rc=C0000005 leaks=0`)

Implemented via helper binary `\APEX\EXTM29L.EXE` (`apps/ext_compat/ext_m29l.c`):

- **`--leak` mode:** Acquires read + write FAT32 file handles (`\M29\LEAKTMP.TXT`), directory-enumeration handle, both ends of an anonymous pipe, an `Event`, an owned `Mutex`, a `Semaphore`, `64 KiB` `VirtualAlloc`, `4 KiB` `HeapAlloc`, a hidden top-level window, solid brush, memory DC, `16x16` 32-bpp DIB section, and rectangular `HRGN`; prints `"LEAK_ARMED\n"`; calls `ExitProcess(7)` **without closing any resource**. Parent verifies exit code `7`, `0` leaked kernel/GDI/page counters across all pools, and deletes `\M29\LEAKTMP.TXT` cleanly (proving the open write handle was released).
- **`--fault` mode:** Acquires file, pipe, `Event`, and `64 KiB` `VirtualAlloc`; prints `"FAULT_ARMED\n"`; dereferences unmapped user VA `0x0000000000001000`. Kernel terminates **only** the child with **`STATUS_ACCESS_VIOLATION` (`0xC0000005`)**; parent survives, verifies `0` leaked resources and intact `C:\M29\SENTINEL.TXT`.

### Group 6 — Repeated Launch, Operation & Teardown Cycles (`[M29_CYCLES] completed=5/5 leaks=0`)

Runs `5` consecutive full iterations, each executing: (a) `MD2HTML.EXE --github \APEX\M27DOC.MD` (exact length & CRC-32), (b) `MINIGZIP.EXE -c -6` over `stdin` pipe (verifying gzip magic `1F 8B`), (c) `XXD.EXE \APEX\M16FIX.TXT` (exact length), (d) `EXTM29L.EXE --leak` + delete `\M29\LEAKTMP.TXT`, (e) `4 KiB` FAT32 `CYC0..4.TMP` write/readback/CRC-32/delete, and (f) GUI window + brush + memDC + `16x16` DIB + `HRGN` create/select/touch/destroy — asserting `0` leaked counters and intact sentinel after every single cycle.

### Cold Boot 2 Persistence & Host Disk Oracle

- **Guest Boot 2 (`extm29-persist`):** Confirms `[M29_PERSIST] PASS sentinel=64:978576E4 temps_absent=7/7 leaks=0` and zero kernel handle/page leaks.
- **Host oracle (`tools/run_m29_hardening.py`):** Extracts MBR partition 1 (`offset = 1,048,576 B`), verifies `fsck.fat -n` returns `0`, extracts `::/M29/SENTINEL.TXT` via `mcopy` checking exact `64 B` + CRC-32 `0x978576E4`, and confirms via `mdir` that all `7` temp files (`LEAKTMP.TXT`, `PTRTMP.TXT`, `CYC0.TMP`–`CYC4.TMP`) are absent.
- **Negative self-tests:** `10/10` log mutations (`tools/verify_qemu_log.sh --m29-self-test`) + `6/6` sentinel/temp-cleanup mutations (`tools/run_m29_hardening.py --self-test`).

## 4. Explicitly Unsupported Behaviors (Not Claimed Working in `v0.4.0`)

- **Named synchronization objects, named pipes, and overlapped/async I/O** — return `ERROR_NOT_SUPPORTED` (`50`).
- **Direct `PAGE_EXECUTE_READWRITE` (RWX) memory or PE sections** — rejected under strict W^X.
- **FAT32 long filenames (LFN), non-`C:` drive letters, paths deeper than `8` directories, or single-file writes `> 256 KiB`**.
- **Ring 3 `.pdata`/`.xdata` table-based SEH unwinding & TLS directory callbacks** — unhandled Ring 3 faults deterministically terminate the faulting process (`0xC0000005`).
- **32-bit PE32 user-mode binaries on AMD64** — planned post-`v0.4.0` (`docs/PE32_ON_AMD64_COMPATIBILITY_PLAN.md`).
- **32-bit kernel drivers (`.sys`), SMP/APIC, AHCI/NVMe DMA, `ucrtbase.dll`, and arbitrary Windows/Wine/Qt applications**.
