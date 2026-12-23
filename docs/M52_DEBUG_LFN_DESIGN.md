# Milestone 52 Design: Win NT Debugging Suite & Writable VFAT LFN

## 1. Purpose

Before expanding into live networking (M53), USB xHCI (M54), File Explorer/Task Manager (M55), and third-party Windows NT binaries / browsers (M56–M57), Paragon OS needs two foundational developer and filesystem capabilities:

1. **Win NT PE64 Debugging Suite:** Fast host-side pre-flight auditing and structured in-guest crash/module/stub diagnostics so testing arbitrary Windows NT x64 binaries produces actionable output instead of opaque load failures or silent faults.
2. **Writable VFAT Long File Names (LFN, `0x0F`):** Upgrading M47's read-only LFN resolver to full read/write LFN creation, subdirectory creation, enumeration, and orphan-free deletion — verified clean by `fsck.fat -n`.

## 2. Win NT Debugging Suite Components

### 2.1 Host Pre-Flight Import Auditor (`tools/apex_deps.py`)
- Inspects any PE32+ `.exe` or `.dll` (or directory tree) against Paragon Core contracts (`base/subsys/contracts/*.exports.json`), Wine `10.0` DLLs, 15 MIT Tier 2 DLLs, and optional extra search directories.
- Reports transitive DLL closure, missing DLLs, missing named/ordinal symbols, delay-load imports, and `.reloc` / `.pdata` / TLS directory presence in both human-readable and `--json` formats.
- Returns exit code `0` when the import closure is satisfied and `1` when missing DLLs or symbols remain.

### 2.2 In-Guest `[DBG_LOAD]` Module-Base Telemetry
- Emitted on COM1 from `base/ntos/mm/amd64/vmm64.c` whenever a Ring 3 PE64 executable or DLL is mapped:
  ```text
  [DBG_LOAD] module=<NAME> base=0x<HEX> size=0x<HEX> entry=0x<HEX> pdata=0x<VA>:0x<SZ>
  ```
- Tracks an in-kernel per-process module table (`APEX_DBG_MODULE`, up to 64 loaded modules) cleared cleanly on process teardown (zero pool/PFN impact).

### 2.3 In-Guest `.pdata` Crash Stack-Trace Dumper
- On any contained Ring 3 exception (`#PF`, `#GP`, `#UD`, `#DE`, etc.) in `base/ntos/ke/amd64/arch64.c`:
  - Resolves faulting `RIP` against the active process's loaded module table (`mod=<NAME>+0x<RVA>`).
  - Performs binary search over the module's `.pdata` `RUNTIME_FUNCTION` table (`BeginAddress`, `EndAddress`, `UnwindData`) to report the exact enclosing function bounds (`pdata=[0x<Begin>..0x<End>]`).
  - Performs a bounded, page-validated RBP frame walk (up to 8 frames) emitting `[DBG_CRASH]` and `[DBG_FRAME] #0..#7` lines on COM1 without risking a nested kernel `#PF`.

### 2.4 `OutputDebugString` & `[STUB_HIT]` Telemetry
- `OutputDebugStringA` / `OutputDebugStringW` in `KERNEL32.DLL` emit clean `[ODS]`-tagged lines on COM1.
- Tier 2 fallback stubs emit structured `[STUB_HIT] <DLL>!<Func>` diagnostics on COM1 when invoked by third-party PE64 binaries.

## 3. Writable VFAT LFN (`drivers/fs/fat32.c`)

- **Short 8.3 Alias Generation:** Any filename that is not already a valid uppercase 8.3 name (e.g., mixed case, >8 char stem, >3 char extension, multiple dots, spaces) generates a Microsoft-compliant `8.3` basis name (`STEM~1.EXT`, incrementing `~1`..`~999999` on collision in the target directory) and computes the exact 8-bit `fat32_lfn_checksum(name83)`.
- **Contiguous LFN + 8.3 Slot Allocation:** Finds `N + 1` contiguous free/deleted (`0x00` or `0xE5`) 32-byte slots in the target directory cluster chain (extending the directory cluster chain cleanly if needed) and writes `N` UCS-2 LFN entries (`Order = 0x40|N .. 1`, `Attr = 0x0F`, `Type = 0`, `FirstClusterLow = 0`, `0x0000` terminator, `0xFFFF` pad) immediately before the `8.3` entry.
- **Orphan-Free Deletion (`Fat32DeleteFile`):** Locates the target `8.3` entry and marks both the `8.3` entry and all contiguous preceding LFN entries matching its checksum as `0xE5`, guaranteeing zero orphaned LFN entries under `fsck.fat -n`.
- **LFN-Aware Enumeration (`Fat32EnumerateDirectory`):** Reassembles valid LFN chains via `FAT32_LFN_ACCUM` and returns the full LFN name (falling back to formatted 8.3 when no LFN chain precedes the entry).

## 4. CI Qualification Gates (`.github/workflows/m52-debug-lfn.yml`)

1. `tools/apex_deps.py --self-test` + live audit of Paragon release binaries (`EXTM28.EXE`, `CMD.EXE`).
2. Host C unit test (`tools/m52_debug_lfn/host_m52_lfn_test.c`) exercising LFN file create, read-back, overwrite, collision (`~1`/`~2`), nested LFN `mkdir`, LFN enumeration, and orphan-free LFN delete on a real FAT32 image, verified with `fsck.fat -n`.
3. Live QEMU qualification (`tools/m52_debug_lfn/run_m52_qual.py`):
   - Boots the built kernel + disk in QEMU diagnostic mode.
   - Verifies `[DBG_LOAD]` telemetry on PE64 execution.
   - Executes a Ring 3 crash fixture (`M52CRASH.EXE`) with real `.pdata` and verifies `[DBG_CRASH]`, `[DBG_FRAME] #0` with `.pdata` bounds, fault containment, and `0` kernel leaks.
   - Exercises live in-guest writable LFN create/read/mkdir/delete and validates the resulting disk image with host `fsck.fat -n`.
