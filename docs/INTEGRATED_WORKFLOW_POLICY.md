# Milestone 21 — Integrated Application Workflow Policy (`v0.2.38-m21`)

Milestone 21 closes the `M18–M21` roadmap (`docs/ROADMAP_M18_M21.md`) by exercising **storage (`M18`)**, **dual-CR3 child processes & redirected anonymous stdout pipes (`M19`)**, **preemptive Ring 3 concurrency (`M17`)**, **external Ring 3 GUI (`M20`)**, and an **unmodified third-party console binary (`XXD.EXE`, `M16`)** together inside one repeatable end-to-end workflow.

## 1. Orchestrator (`apps/ext_compat/ext_m21.c` -> `\APEX\EXTM21.EXE`)

Separately compiled with `x86_64-w64-mingw32-gcc -O2 -std=c11 -nostdlib -fno-builtin -fno-asynchronous-unwind-tables -e WinMainCRTStartup -Wl,--subsystem,windows -Wl,--image-base,0x140000000`, importing strictly from `KERNEL32.DLL`, `USER32.DLL`, and `GDI32.DLL`.

1. **FAT32 Input & Seed:** Verifies `\APEX\M16FIX.TXT` (`48 B`) and writes deterministic `\APEX\M21IN.BIN` (`1,024 B`, 64 lines of `M21R00_APEX_OK!\n` .. `M21R63_APEX_OK!\n`).
2. **Parent GUI Lifetime Across Child Spawns:** Registers and creates `ApexM21WorkflowWnd` `(100, 80, 600, 420)` (client `588x387`) via pure Ring 3 `USER32.DLL` (zero `KeUserModeCallback`) **before** launching child processes, verifying child teardown (`gui64_cleanup_proc(child)`) preserves parent window state.
3. **Concurrent Worker Thread (`M17`):** Spawns a Ring 3 worker thread executing 64 `CRITICAL_SECTION`-protected `HeapAlloc`/`HeapFree` cycles and checksums concurrently with an unmodified `\APEX\XXD.EXE` child process under `200 Hz` PIT preemption.
4. **3x Repeat Integrated Loop (`M16` + `M18` + `M19`):**
   - Spawns unmodified `\APEX\XXD.EXE \APEX\M16FIX.TXT` with redirected stdout pipe (`STARTF_USESTDHANDLES`), captures `204 B`, matches exact `apps/ext_compat/m16_expected.txt` bytes, writes `\APEX\M21OUT.TXT` (`CREATE_ALWAYS`), closes, reopens, and verifies byte-for-byte.
   - Spawns unmodified `\APEX\XXD.EXE \APEX\M21IN.BIN` with redirected stdout pipe drained in `256 B` chunks, streaming `4,352 B` (`> 2,048 B` kernel pipe buffer and `> 4,096 B` single FAT32 cluster), matches exact expected `xxd` bytes, writes `\APEX\M21BIG.TXT` (`CREATE_ALWAYS`, reclaiming prior 2-cluster chains across repeats), closes, reopens, and verifies byte-for-byte.
   - Asserts `0` leaked open files (`APEX64_PROC_INFO_OPEN_FILES`), `0` leaked pipes (`APEX64_PROC_INFO_ACTIVE_PIPES`), `0` leaked child process slots (`APEX64_PROC_INFO_ACTIVE_PROCS`), and `0` leaked physical frames (`APEX64_PROC_INFO_ACTIVE_PFN`) on every iteration.
5. **Injected Failure Paths:**
   - **Missing child executable:** `CreateProcessA("\APEX\NO_SUCH.EXE", ...)` returns `0` with `ERROR_FILE_NOT_FOUND` (`2`) and `0` leaked pipes/processes.
   - **FAT32 write fault:** Seeds `\APEX\M21INJ.TXT` (`16 B`, `M21-INJ-SAFE-OK!`), arms `SYSCALL64_FS_INJECT_FAIL(1)`, asserts `WriteFile(..., 4352)` fails with `ERROR_WRITE_FAULT` (`29`), disarms fault injection, verifies `\APEX\M21INJ.TXT`, `\APEX\M21OUT.TXT`, and `\APEX\M21BIG.TXT` remain uncorrupted, and verifies `0` leaked handles/PFN frames.
6. **Serial-Synced Headless QMP GUI Summary (`M20`):**
   - **State 0 (`[M21_PAINTED]`):** Renders emerald PASS banner (`#18A858`), cyan/gold swatches, status text, and the live first 34 ASCII bytes captured from `XXD.EXE` (`00000000: 4175 6265 726f 6e2d 4f53`).
   - **State 1 (`[M21_INPUT_ACK]` after QMP `send-key ret`):** Transitions to audit summary view (royal-blue banner `#2868E0`, violet/coral swatches, zero-leak & injected-fault counters).
   - **Teardown (after QMP `send-key esc`):** `DestroyWindow` -> `PostQuitMessage(0)` -> `UnregisterClassW`, verifying `0` active windows, brushes, DCs, files, pipes, child processes, and PFN leaks in both Ring 3 (`0x1015` / `0x001D`) and Ring 0 (`Ps64QueryResourceCounts` + `Mm64GetActivePages`).

## 2. Canonical Persisted FAT32 SHA-256 Oracles

| Path | Size | SHA-256 |
| :--- | ---: | :--- |
| `\APEX\M21OUT.TXT` | `204 B` | `8a949b268c821971aef07da6a12afe657158beec695304b87c34869d9ca20320` |
| `\APEX\M21BIG.TXT` | `4,352 B` | `bcd10c06a71d420b7265a26b6738195ee416a53355d4267e50a04a64a1d302e0` |
| `\APEX\M21IN.BIN` | `1,024 B` | `c8d93d2928ef076d2ad606a6bd8f8dc2bba712bf1401cefebcca8d0496060871` |
| `\APEX\M21INJ.TXT` | `16 B` | `d73ecb5acd9ca3630b54319356854b786f8276b3ab5753ca368bf4145592c160` |

CI validates partition 1 rootlessly with `fsck.fat -n -v` and `mcopy | sha256sum` after Boot 1, then boots a fresh QEMU guest (`extm21-verify` -> `\APEX\EXTM21.EXE --verify-persist`) to verify end-to-end persistence and zero leaks.
