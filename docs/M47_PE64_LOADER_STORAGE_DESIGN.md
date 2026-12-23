# M47 Design & Interface Contract: PE64 Loader, VMM & Storage Prerequisites

**Status:** Design Phase (Running in parallel with M46 — `2026-12-15`)  
**Baseline:** `main` (`104667fccfa5f04507c045664d96d8b737287cf0`), WO 8 closure audit (`Run 49541592242`)

---

## 1. Objective & Scoped Compatibility Profile

M47 retires the exact structural PE64, memory, and storage barriers measured in the WO 8 closure audit (`28` files / `71,287,308 B`, `6` DLLs exceeding the `2 MiB` pool limit up to `33.1 MiB` `libicudt78.dll`, `20/28` non-8.3 filenames, `28` `.pdata` tables, `10` TLS directories, `27` `DllMain` entry points) **without** breaking any existing M45 invariant (`331` locked core DLL exports, `IMAGE_FILE_RELOCS_STRIPPED` fixed-base refusal, WO 6 `0`-leak teardown, WO 7 offline reproducibility).

---

## 2. Single Qualification Storage Path (Entry Decision)

- **Chosen Path:** **Read-only FAT32 Long File Name (LFN) support** (`VFAT` 0x0F directory entries, UTF-16LE to ASCII/case-insensitive match with 8.3 checksum validation) on a **larger disposable qualification disk image** (e.g., `128 MiB`–`256 MiB` FAT32 qualification volume built offline in CI, keeping the shipping `16 MiB` base template intact for Base Developer Preview tests).
- **Rationale:** Avoids gating M47 on both FAT32 LFN and `ext2` runtime PE staging simultaneously. Existing writable strict-8.3 FAT32 paths (`\APEX\`, `\M28\`) remain strictly preserved and untouched.
- **Namespace Protection (Anti-Shadowing):**
  - Private DLL lookup is scoped strictly to the launched fixture's directory (e.g., `\QUAL\...`).
  - Protected system DLLs in `\APEX\` (`KERNEL32.DLL`, `MSVCRT.DLL`, `USER32.DLL`, `GDI32.DLL`) cannot be shadowed by fixture-local copies unless explicitly governed by the M48 Wine boundary policy.

---

## 3. Core Engineering Deliverables

1. **Page-Backed VMM Image Mapping (> `2 MiB` Ceiling):**
   - Replace kernel-pool full-file buffering for PE64 images with page-backed VMM/section mappings allocated directly from the physical frame allocator (`Mm64AllocPage` / user-space virtual section ranges).
   - Must support mapping images above `2 MiB` and through the largest selected dependency (`>= 34 MiB`, covering `libicudt78.dll` at `33.1 MiB`) with per-section `W^X` page protections (`.text` RX, `.rdata` R, `.data`/`.bss` RW).
   - Full PFN reclamation on process exit and on partial-load failure rollback (`0` PFN/pool leaks under WO 6 telemetry).
2. **PE32+ Base Relocations (Preserving Fixed-Base Refusal):**
   - Implement `.reloc` (`IMAGE_DIRECTORY_ENTRY_BASERELOC`, `IMAGE_REL_BASED_DIR64` / `IMAGE_REL_BASED_HIGHLOW` / `IMAGE_REL_BASED_ABSOLUTE`) when a relocatable DLL's preferred `ImageBase` collides with an already-mapped image.
   - Strictly preserve WO 5 refusal (`STATUS_CONFLICTING_ADDRESSES`) when `IMAGE_FILE_RELOCS_STRIPPED` (`COFF.Characteristics & 0x0001`) is set and a base conflict occurs.
3. **`DllMain` & TLS Lifecycle:**
   - Invoke `DllMain(hinstDLL, DLL_PROCESS_ATTACH, NULL)` in topological dependency order after IAT resolution and relocations; invoke `DLL_PROCESS_DETACH` in reverse order on clean unload/exit.
   - Support PE32+ `IMAGE_DIRECTORY_ENTRY_TLS`: allocate per-thread TLS slot array referenced from `TEB64`, copy `.tls` template data, write `*AddressOfIndex`, and invoke static TLS callbacks (`DLL_PROCESS_ATTACH`/`DLL_THREAD_ATTACH`/`DLL_THREAD_DETACH`/`DLL_PROCESS_DETACH`).
4. **Guest-Usable `.pdata` / SEH Unwind:**
   - Register loaded module `.pdata` (`IMAGE_DIRECTORY_ENTRY_EXCEPTION`, `RUNTIME_FUNCTION` table) in the per-process module list and expose `RtlLookupFunctionEntry` / `RtlVirtualUnwind` (or kernel-assisted unwind dispatch) sufficient for C++/SEH exceptions crossing a DLL boundary in MinGW-w64 SEH binaries (`libgcc_s_seh-1.dll`).
5. **Partial-Load Failure Rollback:**
   - If any transitive dependency fails to load, relocate, or returns `FALSE` from `DllMain`, unwind all previously initialized DLLs (`DLL_PROCESS_DETACH`), unmap all sections, free all PFNs/TLS slots/handles, and return a clean NTSTATUS with `0` leaks.

---

## 4. Mandatory 7-Row Interface Contract

| Contract Axis | Specification |
| :--- | :--- |
| **ABI** | Preserves all `331` locked WO 5 core DLL exports verbatim; extends internal loader/VMM structures (`LDR64_MODULE`, `TEB64` TLS pointer, `.pdata` table registration). |
| **Execution context** | Loader and VMM mapping execute at `PASSIVE_LEVEL` in process context; `DllMain`, TLS callbacks, and SEH unwind execute in Ring 3 user mode. |
| **Ownership** | Process address space (`CR3`) owns all page-backed PE sections, `.pdata` records, and TLS blocks; teardown is owned by `Ps64TeardownProcess`. |
| **Asynchrony** | Serialized per-process loader lock (`LOADING`/`UNLOADING` invariants from M17 preserved). |
| **Failure** | Any missing dependency, invalid `.reloc`, `IMAGE_FILE_RELOCS_STRIPPED` conflict, or `DllMain` `FALSE` return triggers deterministic full rollback before entry. |
| **Teardown** | Reverse-order `DLL_PROCESS_DETACH` + TLS cleanup + full PFN/VMM unmap, audited by `[QUAL64_STATS]` (`0 B` pool delta, `0` PFN/handle leaks). |
| **Coverage** | Non-Qt stock MinGW-w64 fixtures compiled independently and verified on both Windows NT and Paragon OS: LFN lookup, `>2 MiB` & `~34 MiB` dummy/payload DLL mapping, genuine base-conflict relocation, `DllMain` + TLS init/cleanup, cross-DLL C++/SEH throw/catch unwind, and partial-load failure rollback. |
