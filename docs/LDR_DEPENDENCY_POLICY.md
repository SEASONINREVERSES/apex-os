# Paragon Loader Dependency & Export Policy

This document specifies how the shared Paragon PE loader (`lib/apex_ldr/ldr.c`) and the amd64 kernel loader (`base/ntos/mm/amd64/vmm64.c`) handle export edge cases, module lifecycle states, cyclic imports, and failure unwinding.

## 1. Zero-RVA Export Slots

- Both `LdrGetExportByNameEx` and `LdrGetExportByOrdinalEx` explicitly reject any export table entry whose function RVA is `0` (`STATUS_UNSUCCESSFUL`).
- A zero-RVA slot represents an unimplemented or empty ordinal slot and must never resolve to `image_base + 0` (the DOS header).

## 2. Explicit Module Lifecycle States

Each slot in the loader module registry (`APEX_LDR_MODULE`) carries an explicit `State` (`APEX_LDR_MOD_STATE`):

1. `APEX_LDR_STATE_FREE` (`0`): Unused registry slot.
2. `APEX_LDR_STATE_LOADING` (`1`): Reserved via `LdrBeginModuleLoad` before a DLL is read, mapped, relocated, or has its own imports resolved.
   - A `LOADING` module is **never exposed as loaded**: `LdrFindModuleByName`, `LdrGetLoadedModuleCount`, and export forwarder resolution ignore `LOADING` slots.
   - `LdrIsModuleLoading` and `LdrGetLoadingModuleCount` allow the loader and tests to observe active in-flight loads.
3. `APEX_LDR_STATE_LOADED` (`2`): Committed via `LdrCommitModuleLoad` (or `LdrRegisterModule`) only after mapping, relocations, import resolution, and final page protections all succeed.

## 3. Cyclic Import Policy

- **Policy: Cyclic DLL imports are explicitly rejected.**
- Self-imports (`A.DLL -> A.DLL`) and multi-DLL cycles (`A.DLL -> B.DLL -> A.DLL`, or longer cycles) are detected deterministically via `LdrIsModuleLoading` before invoking the `on_demand_loader` callback, returning `STATUS_DLL_INIT_FAILED` (`0xC0000142`).
- Cycles terminate immediately without unbounded recursion and without exposing any partially initialized module as loaded.

## 4. Failure Unwinding & Reference Preservation

- Before resolving imports, `Pe64LoadImage` snapshots both the active module slot mask and every pre-existing module's `RefCount` via `LdrSnapshotState`.
- On any failure (relocation, cycle detection, missing DLL/export, or page-protection error):
  - `LdrAbortModuleLoad` clears the in-flight `LOADING` slot.
  - `LdrRollbackState` evicts and unmaps every newly created `LOADING` or `LOADED` transitive dependency not present in the snapshot.
  - Every previously loaded module remains mapped and intact with its exact pre-load `RefCount` restored.
