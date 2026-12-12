# Apex OS — Filesystem Namespace & File Operations Policy (Milestone 25 / `v0.3.2-m25`)

This document defines the bounded filesystem namespace, strict 8.3 path rules, per-process current working directory (CWD), file positioning/truncation/append semantics, directory enumeration limits, sharing-violation guards, and failure-rollback guarantees for **Apex OS** `amd64` starting in **`v0.3.2-m25`**.

It extends `docs/WRITABLE_FAT32_POLICY.md` (Milestone 18, which remains valid for `\APEX\<8.3>` sequential writes and injected-fault rollback).

## 1. Bounded Scope & Explicit Non-Goals
- **Storage driver:** Synchronous ATA PIO (`drivers/storage/ata_pio.c`) with ATA `CACHE FLUSH` (`0xE7`) per sector, 16 MiB MBR + FAT32 Partition 1 (`LBA 2048`, 4 KiB clusters, dual `FAT1`/`FAT2`, FSInfo sectors `1` and `7`).
- **Namespace scope:** Full mounted FAT32 volume rooted at `\` (`C:\`), supporting nested subdirectories up to **`APEX64_MAX_PATH_DEPTH = 8`** segments and canonical path length up to **`127` bytes** (excluding NUL).
- **Filename rules (strict 8.3 only):** Every canonical path segment must match `[A-Za-z0-9_-]{1,8}(.[A-Za-z0-9_-]{1,3})?`. Trailing bare dots (`FOO.`), leading dots (`.FOO`), multiple dots, spaces, and control characters are rejected. Lookups are case-insensitive; directory entries are stored uppercase.
- **Explicit non-goals (deferred outside `v0.3.0`–`v0.4.0`):**
  - FAT32 long filenames (LFN — zero `0x0F` entries created; existing LFN entries skipped on lookup/enumeration)
  - AHCI / DMA / NVMe storage drivers
  - Multiple drive letters or mount points (only `C:` / unprefixed `\` supported)
  - Hard links, symlinks, junctions, byte-range locks, ACLs, sparse extents, async/overlapped I/O, or power-loss journaling/WAL
  - Architecture parity on frozen `i386` (`i386-freeze-v0.2.38c`)

## 2. Path Canonicalization & Per-Process Current Working Directory
- **Drive prefix:** Optional `C:` or `c:` is stripped. Any other drive letter (`A:`–`Z:` except `C:`) fails with `STATUS_OBJECT_PATH_NOT_FOUND` (`ERROR_PATH_NOT_FOUND = 3`).
- **Separators:** Both `\` and `/` are accepted and normalized to `\`. Repeated separators collapse (`\WORK///SUB` -> `\WORK\SUB`). Trailing separators are stripped except for root `\`.
- **Dot & dot-dot components:** `.` is a no-op; `..` pops one segment. Popping above root clamps at `\` (standard Win32 behavior).
- **Default CWD:** Every top-level Ring 3 process starts with CWD `\APEX` (`GetCurrentDirectoryA` reports `C:\APEX`), preserving M13–M24 relative-path compatibility.
- **CWD changes & inheritance:**
  - `SetCurrentDirectoryA` canonicalizes the target against the caller's CWD, requires it to exist and carry `FILE_ATTRIBUTE_DIRECTORY` (`0x10`), and rejects missing paths (`ERROR_PATH_NOT_FOUND = 3`) and regular files (`ERROR_DIRECTORY = 267`).
  - `CreateProcessA` inherits the parent's CWD when `lpCurrentDirectory == NULL`. When non-NULL, the kernel validates that `lpCurrentDirectory` resolves to an existing directory before spawning the child (failing with `ERROR_DIRECTORY = 267` or `ERROR_PATH_NOT_FOUND = 3` on mismatch).
  - `GetFullPathNameA` resolves relative/`.`/`..` paths against the caller's CWD into `C:\...` form without requiring the leaf object to exist.

## 3. Creation Dispositions, Access Modes, Seeking & Truncation
| Disposition | Win32 Value | Behavior (Writable) |
| :--- | :--- | :--- |
| `CREATE_NEW` | `1` | Create 0-byte file; fail `ERROR_FILE_EXISTS` (`80`) if present. |
| `CREATE_ALWAYS` | `2` | Create 0-byte file or truncate existing file (sets `ERROR_ALREADY_EXISTS = 183` when overwriting). |
| `OPEN_EXISTING` | `3` | Open existing file preserving bytes; fail `ERROR_FILE_NOT_FOUND` (`2`) if missing. |
| `OPEN_ALWAYS` | `4` | Open existing file (`ERROR_ALREADY_EXISTS = 183`, contents preserved) or create 0-byte file (`ERROR_SUCCESS = 0`) if missing. |
| `TRUNCATE_EXISTING` | `5` | Truncate existing file to 0 bytes; fail `ERROR_FILE_NOT_FOUND` (`2`) if missing. |
| Other values | e.g. `99` | Rejected with `ERROR_NOT_SUPPORTED` (`50`). |

- **Opening a directory via `CreateFileA`:** Rejected with `ERROR_ACCESS_DENIED` (`5`).
- **Append-only mode (`FILE_APPEND_DATA = 0x00000004`):** When `FILE_APPEND_DATA` is requested without `GENERIC_WRITE` (`0x40000000`) and without `FILE_WRITE_DATA` (`0x00000002`), the file handle is marked append-only: every `WriteFile` writes at the current end-of-file regardless of prior `SetFilePointer` calls.
- **Maximum file size:** Bounded to `256 KiB` (`262,144` bytes). Writes or truncations/extensions exceeding `256 KiB` or free cluster capacity fail with `ERROR_DISK_FULL` (`112`).
- **Seeking (`SetFilePointer` / `SetFilePointerEx`):** Supports `FILE_BEGIN` (`0`), `FILE_CURRENT` (`1`), and `FILE_END` (`2`) on disk file handles. Negative resulting positions fail with `ERROR_NEGATIVE_SEEK` (`131`). Positions `> 256 KiB` fail with `ERROR_INVALID_PARAMETER` (`87`). Seeking past EOF up to `256 KiB` is permitted: subsequent `ReadFile` returns `0` bytes (EOF), and subsequent `WriteFile` on a writable handle zero-fills the gap before flushing. Seeking on pipe/console/invalid handles fails with `ERROR_INVALID_HANDLE` (`6`).
- **Truncation / extension (`SetEndOfFile`):** Requires a writable file handle (`ERROR_ACCESS_DENIED = 5` on read-only). Sets file length to the current offset (`<= 256 KiB`), zero-filling on extension or reclaiming superseded clusters on shrink, and commits synchronously to disk.
- **Flush (`FlushFileBuffers`):** Returns success on open writable disk handles (writes are already synchronous), `ERROR_ACCESS_DENIED` (`5`) on read-only handles, and `ERROR_INVALID_HANDLE` (`6`) on invalid handles.

## 4. Directory, Delete, Rename & Move Semantics (FAT32 Spec Compliance)
- **`CreateDirectoryA` (`Fat32CreateDirectory`):** Allocates 1 zeroed cluster initialized with valid `.` (`FirstCluster = self`) and `..` (**`FirstCluster = 0` when parent is `RootCluster`**, else `parent_cluster`, required by `fsck.fat`). Commits the new directory cluster before writing the parent entry. Rejects existing entries (`ERROR_ALREADY_EXISTS = 183`), missing parents (`ERROR_PATH_NOT_FOUND = 3`), invalid 8.3 names (`ERROR_PATH_NOT_FOUND = 3`), and depth `> 8`.
- **`RemoveDirectoryA` (`Fat32RemoveDirectory`):** Rejects root `\` (`ERROR_ACCESS_DENIED = 5`), regular files (`ERROR_DIRECTORY = 267`), non-empty directories containing any active entry besides `.` and `..` (`ERROR_DIR_NOT_EMPTY = 145`), and active process CWDs or ancestors of open files (`ERROR_SHARING_VIOLATION = 32`). Marks the parent entry `0xE5` first, then reclaims the directory's cluster chain and updates FSInfo.
- **`DeleteFileA` (`Fat32DeleteFile`):** Rejects root `\` and directories (`ERROR_ACCESS_DENIED = 5`), missing files (`ERROR_FILE_NOT_FOUND = 2`), missing parent directories (`ERROR_PATH_NOT_FOUND = 3`), and files with open handles (`ERROR_SHARING_VIOLATION = 32`). Marks the parent entry `0xE5` first, then frees the file's cluster chain and updates FSInfo.
- **`MoveFileA` / `MoveFileExA` (`Fat32MovePath`):**
  - Same-canonical-path move returns success as a no-op if the source exists.
  - Moving a directory into itself or any descendant fails with `ERROR_INVALID_PARAMETER` (`87`).
  - Existing destinations fail with `ERROR_ALREADY_EXISTS` (`183`) unless `MOVEFILE_REPLACE_EXISTING` (`0x1`) is set. Replacing a directory (or replacing a file with a directory) is rejected with `ERROR_ACCESS_DENIED` (`5`).
  - Open-handle conflict on source, destination, or any descendant of a moved directory fails with `ERROR_SHARING_VIOLATION` (`32`).
  - Same-directory renames update the directory entry without copying file data clusters. Same-cluster replace-existing updates destination and marks source `0xE5` in a single cluster write.
  - Cross-directory **subdirectory** moves rewrite the moved directory's `..` entry (`0` if moved to root, else new parent cluster) before marking the source entry `0xE5`, keeping the directory graph valid for `fsck.fat -n -v`.

## 5. Directory Enumeration Bounds
- **Handle namespace:** `APEX64_FIND_HANDLE_BASE = 0x7200`, `APEX64_MAX_FIND_HANDLES = 8` per process (closed via `FindClose`, automatically reclaimed on process exit, tracked in `APEX64_PROC_INFO_ACTIVE_FINDS = 13`).
- **Snapshot model:** `FindFirstFileA` snapshots up to `APEX64_MAX_FIND_ENTRIES = 128` matching entries from the target directory cluster chain into a tagged kernel pool buffer (`FAT3`), skipping `0xE5` deleted slots, LFN (`0x0F`), and volume labels (`0x08`). Mutations during enumeration cannot corrupt traversal state.
- **Wildcard rules:** Case-insensitive `*` and `?` matching on 8.3 display names (`NAME.EXT` or `NAME`). Win32 `*.*` also matches extensionless names (including subdirectories, `.`, and `..`).
- **Errors:** Missing directory -> `ERROR_PATH_NOT_FOUND` (`3`); existing directory with zero matches -> `ERROR_FILE_NOT_FOUND` (`2`); exhausted search -> `ERROR_NO_MORE_FILES` (`18`); invalid/double-closed handle -> `ERROR_INVALID_HANDLE` (`6`).

## 6. Write Ordering & Injected I/O Fault Rollback
- All mutating FAT32 operations write new data/directory clusters before publishing directory entries, and reclaim old/deleted cluster chains only after the directory entry update succeeds on disk.
- During error rollback, fault injection (`Fat32InjectWriteFailure`) is temporarily suspended so partially allocated FAT chains or speculative parent directory extensions are freed cleanly in both `FAT1` and `FAT2`, leaving existing files and directories intact with zero orphaned clusters. (Clean I/O error recovery is verified; power-loss crash consistency is not claimed.)

## 7. MSVCRT Buffered File I/O & POSIX Descriptors
- `fopen` supports `r`, `r+`, `w`, `w+`, `a`, `a+` (with optional `b`). Writable disk streams buffer up to `512 B` and flush synchronously on buffer fill, `fflush`, `fseek`, `rewind`, read-after-write switch, or `fclose`. Write flush errors latch `ferror(fp) != 0` and return `EOF` / short counts.
- Low-level POSIX file descriptors `3..18` (`16` slots) back `_open`/`open`, `_close`/`close`, `_read`/`read`, `_write`/`write`, and `_lseek`/`lseek`.
- Minimal CRT namespace helpers added: `remove`, `rename`, `_mkdir`, `_rmdir`, `_chdir`, `_getcwd`.

## 8. exFAT (Experimental) Volume Namespace Policy (Milestone 40)
- **Character encoding & length:** File and directory names are stored on disk as **UTF-16LE** (BMP `U+0001..U+FFFF`), up to **`255` UTF-16 code units** per path component (`EXFAT_MAX_NAME_CHARS = 255`). Paths passed through the UTF-8 API are validated and transcoded to UTF-16LE.
- **Case sensitivity & upcase table:** exFAT is **case-preserving, case-insensitive**. All name comparisons and `NameHash` computations use the **on-disk Up-case Table** (`0x82` directory entry, validated by its 32-bit `TableChecksum` at mount time).
- **Invalid characters & reserved names:** Control characters (`< 0x20`), `"`, `*`, `/`, `:`, `<`, `>`, `?`, `\`, `|`, trailing spaces or dots, `.` / `..`, and Windows DOS/NT reserved device names (`CON`, `PRN`, `AUX`, `NUL`, `COM1`–`COM9`, `LPT1`–`LPT9`, case-insensitive, including with extensions) are rejected with `STATUS_OBJECT_NAME_INVALID`.
- **Large files (>4 GiB):** exFAT uses 64-bit `ValidDataLength` and `DataLength` fields in the Stream Extension (`0xC0`) entry, supporting files above `4 GiB` (verified on a sparse `5 GiB` virtual block device in `host_m40test` `M40-T08`).
- **Explicit limits:** exFAT has **no POSIX permissions, no ACLs, no symbolic links, no hard links, no journaling, and no crash safety**. A set `VolumeDirty` flag (`0x0002`) is never mounted read-write (`STATUS_MEDIA_WRITE_PROTECTED`).
- **Stability & licensing gate (`2026-12-12` owner decision):** Project owner JW marked the exFAT licensing gate resolved on `2026-12-12` (`license_audit_status: "OWNER_RESOLVED"` in `third_party/UPSTREAM_MANIFEST.json`, `EXFAT_LICENSE_GATE_RESOLVED = 1U` in `public/include/apex_exfat.h`). exFAT support is classified as **Experimental** until further notice and must not be presented as stable. Clean volumes may be mounted read-write via `ExfatMount(..., FALSE)`; explicit read-only mounts (`read_only = TRUE` / `EXFAT_MOUNT_READ_ONLY`) and `VolumeDirty` / `VolumeMediaFail` read-write refusals remain enforced. Implemented and tested capabilities cover host/CI (`host_m40test` with `exfatprogs` `mkfs.exfat`/`fsck.exfat -n` and a `5 GiB` sparse fixture) and in-RAM kernel self-test (`m40_selftest`), plus optional installer Partition 2 formatting (`ext2` remains default); exFAT is **not** part of Task D's approved FAT32/ext2 independent boot chain.
