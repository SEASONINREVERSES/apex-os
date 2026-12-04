# Writable FAT32 Application Files Policy (Milestone 18 — v0.2.35)

This document defines the bounded scope, creation modes, file-size limits, flush guarantees, and failure semantics of the **Auberon-OS** `amd64` writable FAT32 path implemented for Milestone 18.

## 1. Bounded Scope & Non-Goals
- **Directory & naming scope:** Writes are bounded to the fixed `\APEX\` directory using valid 8.3 short filenames (`[A-Za-z0-9_-]{1,8}(.[A-Za-z0-9_-]{1,3})?`).
- **Explicit non-goals (out of scope for M18):** Long filenames (LFN), subdirectory creation, file rename, file deletion (`DeleteFileA`), append-only/sparse seeking, and crash-consistency journaling/WAL on FAT32.
- **Architecture scope:** `amd64` only; `i386` retains its verified read-only FAT32 boot and protection-policy checks without claiming writable parity.

## 2. Supported Creation Modes & Error Behavior
| Disposition | Win32 Value | Behavior |
| :--- | :--- | :--- |
| `CREATE_NEW` | `1` | Creates a new 0-byte file; fails with `ERROR_FILE_EXISTS` (`80`) if the file already exists. |
| `CREATE_ALWAYS` | `2` | Creates a new 0-byte file or truncates an existing file to 0 bytes (reclaiming superseded clusters cleanly). |
| `OPEN_EXISTING` | `3` | Opens an existing file for read or write; fails with `ERROR_FILE_NOT_FOUND` (`2`) if missing. |
| `TRUNCATE_EXISTING` | `5` | Truncates an existing file to 0 bytes; fails with `ERROR_FILE_NOT_FOUND` (`2`) if missing. |
| Other values | e.g. `4`, `99` | Rejected on writable opens with `ERROR_NOT_SUPPORTED` (`50`). |

- **Path validation:** Paths outside `\APEX\` or violating 8.3 rules fail with `ERROR_PATH_NOT_FOUND` (`3`).
- **Invalid handles:** `ReadFile`, `WriteFile`, and `CloseHandle` on invalid handles fail with `ERROR_INVALID_HANDLE` (`6`).
- **File-size & capacity limit:** Bounded to `256 KiB` per file and available free FAT32 clusters; writes exceeding either limit fail with `ERROR_DISK_FULL` (`112`).

## 3. Write Ordering, Flush Guarantees & Injected-Failure Semantics
- **Synchronous flush:** `WriteFile` flushes data clusters, dual FAT tables (`FAT1` and `FAT2`), and the updated directory entry synchronously to the ATA PIO disk (with ATA `CACHE FLUSH` `0xE7` per sector) before returning success. Errors are returned immediately (`WriteFile` returns `0` with `GetLastError()` set) and are never silently masked.
- **Zero-byte files:** Represented per FAT32 specification with `FirstCluster = 0` and `FileSize = 0` (consuming 0 data clusters).
- **Write ordering & rollback on I/O failure:** `Fat32WriteWholeFile` allocates and writes the new cluster chain first, commits the directory entry second, and frees the superseded cluster chain last. On an injected I/O write failure (`SYSCALL64_FS_INJECT_FAIL`), newly allocated clusters are freed in `FAT1`/`FAT2`, `WriteFile` returns `0` (`ERROR_WRITE_FAULT = 29`), and the prior committed file remains intact on disk with zero orphaned clusters. (This documents bounded error-path behavior for clean I/O errors; power-loss crash consistency is not claimed.)

## 4. Verification & CI Evidence
- **Guest test (`EXTM18.EXE`):** Separately compiled `amd64` MinGW-w64 executable verifying 10,000-byte multi-cluster chunked write/reopen, 9,000B -> 128B `CREATE_ALWAYS` overwrite/truncation, 0-byte `CREATE_NEW` file, negative error paths, and injected write failure with `0` leaked pages.
- **Rootless host-side disk inspection:** CI installs `dosfstools` and `mtools`, validates FAT32 structural integrity with `fsck.fat -n -v` on Partition 1, and verifies exact SHA-256 digests of `M18OUT.TXT`, `M18OVR.TXT`, `M18ZERO.TXT`, and `M18INJ.TXT` via `mcopy -i build/amd64/apex_disk64.img@@1048576`.
- **Fresh-boot persistence:** A second QEMU `amd64` boot reads the mutated disk image and executes `EXTM18.EXE --verify-persist`, confirming all four files match byte-for-byte after reboot (`0` leaked pages).
