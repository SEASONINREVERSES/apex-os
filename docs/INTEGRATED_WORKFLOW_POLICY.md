# Milestone 21 / 22 — Integrated Application Workflow Policy (`v0.2.39-m22`)

Milestone 21 closed the `M18–M21` roadmap (`docs/ROADMAP_M18_M21.md`) — verified green in [CI Run #69](https://github.com/SEASONINREVERSES/paragon-os/actions/runs/47526285424/job/145693444952) (`v0.2.38c`, `42b154e`, `17/17` steps in `2m 57s`, Step 12 `6s`) — by combining **storage (`M18`)**, **dual-CR3 child processes & redirected anonymous stdout pipes (`M19`)**, **preemptive Ring 3 concurrency (`M17`)**, **external Ring 3 GUI (`M20`)**, and **unmodified `XXD.EXE` (`M16`)** inside one repeatable end-to-end workflow.

**Milestone 22 hardenings** strengthen three verification surfaces without altering kernel semantics: deterministic worker/child overlap proof, explicit per-run pipe backpressure assertions, and bit-exact full-frame desktop teardown restoration against a pre-launch `m21_frame0_desktop.ppm` baseline, executed **3x sequentially on fresh disk copies** in CI.

## 1. Orchestrator (`apps/ext_compat/ext_m21.c` -> `\APEX\EXTM21.EXE`)

Separately compiled with `x86_64-w64-mingw32-gcc -O2 -std=c11 -nostdlib -fno-builtin -fno-asynchronous-unwind-tables -e WinMainCRTStartup -Wl,--subsystem,windows -Wl,--image-base,0x140000000`, importing strictly from `KERNEL32.DLL`, `USER32.DLL`, and `GDI32.DLL`.

1. **Pipe Capacity Invariant (M22):** Queries `APEX64_PROC_INFO_PIPE_BUFSZ` (`5`) and asserts `pipe_bufsz > 0` and `M21_BIG_LEN (4,352 B) > pipe_bufsz (2,048 B)`.
2. **FAT32 Input & Seed:** Verifies `\APEX\M16FIX.TXT` (`48 B`) and writes deterministic `\APEX\M21IN.BIN` (`1,024 B`, 64 lines of `M21R00_APEX_OK!\n` .. `M21R63_APEX_OK!\n`).
3. **Parent GUI Lifetime Across Child Spawns:** Registers and creates `ApexM21WorkflowWnd` `(100, 80, 600, 420)` (client `588x387`, outer footprint with `5 px` drop shadow `(100, 80, 705, 505)`) via pure Ring 3 `USER32.DLL` (zero `KeUserModeCallback`) **before** launching child processes, verifying child teardown preserves parent window state.
4. **Forced Concurrent Worker Thread & Pipe Backpressure Overlap (`M17` + `M19`, hardened in M22):**
   - Spawns `concurrent_worker_fn` executing `CRITICAL_SECTION`-protected `HeapAlloc`/`HeapFree` + FNV-1a checksum cycles (`>= 64` total iterations).
   - Concurrently spawns `\APEX\XXD.EXE \APEX\M21IN.BIN` (`4,352 B > 2,048 B` pipe buffer), sets `g_ChildActive = 1`, and **holds off draining `hRd`** until **both** `g_WorkOverlapIters >= 4` and kernel `APEX64_PROC_INFO_PIPE_BLK_WR(hRd) > 0` are observed while `GetExitCodeProcess` is still `STILL_ACTIVE` (`259`).
   - Drains `4,352 B` in `64 B` chunks, asserts exact `xxd` output, `warm_blk_wr > 0`, `g_WorkOverlapIters >= 4`, clean worker join, and double-`CloseHandle` rejection.
5. **3x Repeat Integrated Loop (`M16` + `M18` + `M19`):**
   - Spawns `\APEX\XXD.EXE \APEX\M16FIX.TXT` -> `204 B` exact oracle -> writes/reads back `\APEX\M21OUT.TXT`.
   - Spawns `\APEX\XXD.EXE \APEX\M21IN.BIN` -> waits for explicit `BlockWriteCount > 0` backpressure before draining in `256 B` chunks -> `4,352 B` exact oracle -> writes/reads back `\APEX\M21BIG.TXT` (reclaiming prior 2-cluster chains across repeats).
   - Asserts `blk_wr > 0` on every `M21IN.BIN` repeat (`repeat_big_blk_wr >= 3`), plus `0` leaked files, pipes, process slots, and PFN frames on every iteration.
6. **Injected Failure Paths:**
   - **Missing child executable:** `CreateProcessA("\APEX\NO_SUCH.EXE", ...)` returns `0` with `ERROR_FILE_NOT_FOUND` (`2`) and `0` leaked pipes/processes.
   - **FAT32 write fault:** Seeds `\APEX\M21INJ.TXT` (`16 B`, `M21-INJ-SAFE-OK!`), reopens with `OPEN_EXISTING`, arms `SYSCALL64_FS_INJECT_FAIL(1)`, asserts `WriteFile(..., 4352)` fails with `ERROR_WRITE_FAULT` (`29`), verifies `\APEX\M21INJ.TXT`, `\APEX\M21OUT.TXT`, and `\APEX\M21BIG.TXT` remain intact, and asserts `0` leaked handles/PFN frames.
7. **Serial-Synced Headless QMP GUI Summary & Full-Frame Teardown (`M20`, hardened in M22):**
   - **Frame 0 (`m21_frame0_desktop.ppm`):** Captured at `[PHASE 8 AMD64 GRAPHICAL SERVER READY]` *before* launching `extm21`.
   - **Frame 1 (`[M21_PAINTED]`):** Exact RGB verification on banner/swatches/background, bright glyph counts on status text and live 34-byte captured `XXD.EXE` hex line, plus `>= 200,000` changed pixels inside `BOX_WINDOW_OUTER = (100, 80, 705, 505)` vs `frame0`.
   - **Frame 2 (`[M21_INPUT_ACK]` after QMP `send-key ret`):** State 1 audit colors, `client_delta >= 180,000`, `text_delta >= 1,000`, `desktop_corner_delta == 0`.
   - **Frame 3 (`m21_frame3_closed.ppm` after QMP `send-key esc`):** `Win32kCompositeDesktop()` renders deterministically (no live clock), so `validate_closed_frame` asserts **`0` diff across all `257,125 px` of `BOX_WINDOW_OUTER`**, **`0` diff across all `16,560 px` of `BOX_TASKBAR_TABS = (88, 570, 640, 600)`**, and **`0` diff across all `480,000 px` (`800x600`)** vs `frame0`.
8. **Telemetry & Negative Self-Tests:**
   - Prints `[EXTM21] Telemetry: rep=3 overlap=<O> work_iters=<W> xcr3_delta=<X> pipe_buf=2048 blk_wr=<BW> blk_rd=<BR> pfn=<P0>-><P1> files=0 pipes=0 procs=0 win=0 gdi=0 dc=0`.
   - `tools/run_m21_qmp.py --self-test` rejects **`8/8`** negative PPM mutations (including single stale drop-shadow pixel at `(703, 503)` and single stale taskbar tab pixel at `(140, 585)`).
   - `tools/verify_qemu_log.sh --m21-self-test` rejects **`8/8`** negative log mutations (including `overlap=0` and `blk_wr=0`, plus strict `pfn=N->N` backreference).

## 2. Canonical Persisted FAT32 SHA-256 Oracles

| Path | Size | SHA-256 |
| :--- | ---: | :--- |
| `\APEX\M21OUT.TXT` | `204 B` | `d3cf6bee42512efda3d7e531445ed99ef507c3191fbd0dae6ed9477178d81a47` |
| `\APEX\M21BIG.TXT` | `4,352 B` | `bcd10c06a71d420b7265a26b6738195ee416a53355d4267e50a04a64a1d302e0` |
| `\APEX\M21IN.BIN` | `1,024 B` | `c8d93d2928ef076d2ad606a6bd8f8dc2bba712bf1401cefebcca8d0496060871` |
| `\APEX\M21INJ.TXT` | `16 B` | `d73ecb5acd9ca3630b54319356854b786f8276b3ab5753ca368bf4145592c160` |

## 3. Known Remaining Gaps (Honest Scope)

- Runs uniprocessor (`-M pc -cpu qemu64`, `1` vCPU) under QEMU TCG; SMP/multi-vCPU races are untested because SMP is not yet implemented.
- Mouse-click input, overlapping sibling Ring 3 windows, and window dragging/resizing are not yet part of the pure Ring 3 `USER32.DLL` surface.
- `3x` repeated CI fresh-disk runs provide strong repeatability against TCG timing variance (~`18s` total), though not long-duration soak testing across hundreds of boots.
