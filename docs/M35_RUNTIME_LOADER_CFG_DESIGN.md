# Paragon OS Milestone 35: Runtime, Loader & Configuration Contracts Design (`0.4.6`)

## 1. Scope & Architecture
Milestone 35 establishes the deterministic runtime, dynamic loader, and configuration contracts required before networking (M36), audio (M37), Wine DLL bring-up (M38), and Qt Widgets execution (M39). All components are clean-room MIT implementations in `public/include/apex_rt_cfg.h` and `lib/apex_rt/rt_cfg.c`, integrating directly with the existing API-Set resolver (`LdrResolveApiSet` in `lib/apex_ldr/ldr.c`) and kernel pool/memory accounting (`ExAllocatePoolWithTag`, `ExQueryPoolStats`, `Mm64GetActivePages`).

## 2. 7-Row Runtime, Loader & Configuration Contract Matrix

| Contract Area | Interface / Entrypoints | Deterministic Behavior & Invariants | Error & Boundary Guarantees |
| :--- | :--- | :--- | :--- |
| **1. Process Environment Block** | `RtEnvInit`, `RtEnvSet`, `RtEnvGet`, `RtEnvDelete`, `RtEnvExpandStrings`, `RtEnvClone` | Case-insensitive keys (`64` vars max, `48B` key / `192B` value), `%VAR%` expansion preserving unknown tokens verbatim, deep clone isolation | `STATUS_INVALID_PARAMETER`, `STATUS_OBJECT_NAME_NOT_FOUND`, `STATUS_BUFFER_TOO_SMALL`, `STATUS_INSUFFICIENT_RESOURCES` |
| **2. Per-Thread TLS** | `RtTlsInit`, `RtTlsAlloc`, `RtTlsFree`, `RtTlsSetValue`, `RtTlsGetValue`, `RtTlsClearThread` | 64-slot bitmap across up to 16 threads; deterministic lowest-free-slot reuse; zero-initialization on alloc/reuse | Returns `APEX_TLS_OUT_OF_INDEXES` (`0xFFFFFFFF`) on 65th alloc; rejects access to unallocated slots |
| **3. Command-Line & Path Normalization** | `RtSplitCommandLine`, `RtNormalizePath` | Win32 quote & backslash-quote escaping rules (`16` args max); canonical `\` separator, `.` / `..` collapse with drive-root clamping | Rejects overflow/null inputs with `STATUS_BUFFER_TOO_SMALL` / `STATUS_INVALID_PARAMETER` |
| **4. DLL Search Order + API-Set** | `LdrResolveDllSearchPath` (integrates `LdrResolveApiSet`) | Strict order: API-Set redirect -> KnownDLLs (`System32`, blocks AppDir shadowing) -> AppDir -> System32 -> WindowsDir -> `PATH` env | Returns `STATUS_DLL_NOT_FOUND` on miss; reports `APEX_LDR_SEARCH_ORIGIN` |
| **5. Dependency DAG Planner** | `LdrPlanInitOrder` | Bottom-up topological attach order (`DllMain(PROCESS_ATTACH)`) and strict reverse detach order (`PROCESS_DETACH`) | DFS 3-color cycle detection rejects circular graphs with `STATUS_DLL_INIT_FAILED` |
| **6. SxS Assembly Matcher** | `LdrMatchSxsAssembly` | Case-insensitive assembly name & architecture (`amd64`/`x86`) filtering; selects highest `(Major, Minor, Build, Revision)` meeting minimum floor | Returns `FALSE` on architecture mismatch or unmet minimum version |
| **7. Transactional Writable Registry & CRC32 Hive** | `RegCreateKey`, `RegOpenKey`, `RegDeleteKey`, `RegEnumSubKeys`, `RegSetValue`, `RegQueryValue`, `RegDeleteValue`, `RegEnumValues`, `RegBeginTx`, `RegCommitTx`, `RegRollbackTx`, `RegSaveHive`, `RegLoadHive` | Auto-creates intermediate parent keys; typed values (`SZ`, `EXPAND_SZ` with `%VAR%` expansion, `DWORD`, `QWORD`, `BINARY`, `MULTI_SZ`); pool-backed transaction snapshot rollback/commit; `APX2` binary hive with IEEE CRC32 | Non-empty parent delete returns `STATUS_DIRECTORY_NOT_EMPTY`; corrupted/truncated hive returns `STATUS_DATA_ERROR`; `0` leaked pool bytes |

## 3. Hard Invariants Preserved
- **Zero `KeUserModeCallback`** and zero i386 source deletions.
- **`VERSION` held at `0.4.1`** so M30.1 release-bundle qualification remains 100% green.
- **Zero dynamic leaks:** Verified under ASan+UBSan (`host_m35test`) and live AMD64 QEMU boot (`Mm64GetActivePages()` + `ExQueryPoolStats()`).
