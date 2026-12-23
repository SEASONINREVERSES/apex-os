# M45 WO 6 — AMD64 Process, Thread, Descendant & Resource Teardown Contract

This document pre-declares the expected AMD64 Ring 3 lifecycle, teardown, fault-containment, and `g_Pool64` resource accounting contract verified by WO 6 (`tools/m45_wo6/run_wo6_lifecycle.py`).

## 1. Process, Thread, and Descendant Teardown Semantics

Paragon OS AMD64 Ring 3 execution (`Ps64RunNativePeImageEx` in `base/ntos/ke/amd64/arch64.c`) provides up to `MAX_USER_PROCS64 = 4` concurrent user process slots (`pidx = 0` root, `pidx = 1..3` child/descendant slots) and `MAX_USER_THREADS64 = 8` concurrent user thread slots.

1. **Non-root child process termination (`pidx > 0`, normal exit or Ring 3 fault):**
   - All threads owned by `pidx` are stopped, marked inactive, and any kernel mutexes owned by those threads are marked abandoned (`ps64_abandon_thread_mutexes_locked`).
   - All file handles, find handles, anonymous pipe ends, and GUI/GDI handles owned by `pidx` are released immediately (`ps64_release_proc_handles(pidx)`, `gui64_cleanup_proc(pidx)`), unblocking any parent pipe reader with EOF.
   - `pidx` is marked `Exited = TRUE` with its `ExitStatus` (for example `0xC0000005` on user-mode page fault), sync waiters on `pidx` are woken, and once all open handles referencing `pidx` are closed, `ps64_try_reap_child_locked` destroys `pidx`'s CR3 address space (`Mm64DestroyAddressSpace`).
   - **Descendant policy (Win32-consistent):** Terminating a non-root child process (`pidx > 0`) does **not** automatically kill its own spawned descendant (`pidx_gc > 0`). The descendant continues executing independently until it exits or faults and is reaped when its handles close.

2. **Root process session termination (`pidx == 0`, normal exit or Ring 3 fault):**
   - `Ps64RunNativePeImageEx` is a foreground single-session Ring 3 container returning control to the kernel/shell.
   - Upon root exit or Ring 3 fault (`Ps64TerminateCurrentNative` -> `cleanup:`), the kernel deterministically sweeps all remaining thread slots (`0..MAX_USER_THREADS64-1`), all remaining non-root process slots (`1..MAX_USER_PROCS64-1`, releasing handles and destroying CR3s), all GUI/GDI objects (`gui64_snapshot_and_cleanup_all`), all pipes (`ps64_reset_all_pipes`), all sync objects (`ps64_reset_all_sync_objs`), and `pidx == 0`'s own CR3 address space (`Mm64DestroyAddressSpace`).

## 2. Warm Baseline and Resource Bounds (`[QUAL64_STATS]`)

Every `\QUAL\` invocation in `apex_mode=diag` resets the per-cycle pool peak (`ExResetPoolPeak()`) before launch and logs `[QUAL64_STATS]` immediately after teardown, reporting **post-teardown live bytes** (`post_pool_live`) separately from **in-cycle peak bytes** (`cycle_pool_peak`).

- **Warm baseline:** Run 1 warm-up cycle of `W6LIFE.EXE` before measuring the steady-state window (`N = 6` repeated cycles) so one-time initialization caches are separated from steady-state behavior.
- **Agreed post-teardown bounds (steady-state cycles and post-fault):**
  - `post_pool_live == pre_pool_live` (`0` bytes unexplained growth across all steady-state cycles and after user-mode fault).
  - `cycle_pool_peak > pre_pool_live` (proves live in-cycle pool activity is captured and distinguished from post-teardown live bytes) and bounded within `POOL64_SIZE` (`2,097,152` B).
  - `double_free == 0` and `tag_mismatch == 0`.
  - `post_pfn == pre_pfn` (`0` leaked 4 KiB physical pages).
  - `files == 0`, `finds == 0`, `pipes == 0`, `procs == 0`, `sync == 0`.

## 3. Same-Boot Post-Fault Desktop Responsiveness & Independent App Completion

After `W6FLT.EXE` triggers a routine user-mode page fault (`Vector = 0x0E`, `CR2 = 0x1000`, `exit_status = 0xC0000005`) and returns cleanly to the kernel with zero leaked resources, the **exact same QEMU boot** (without rebooting) must:

1. Enter the interactive BGA `800x600x32` desktop (`gui-release`).
2. Capture a QMP framebuffer screendump before input, deliver a real QMP mouse click on the Start button, capture a second QMP screendump, and assert a visible non-zero framebuffer pixel change in the Start menu region.
3. Launch a separate independent application (`\APEX\EXTM28.EXE` — APEX DOC STUDIO) via Start menu click, verify `[EXTM28_READY]`, close it via window close click, verify `[EXTM28_EXIT] code=0 gdi_wins=0 gdi_brushes=0 gdi_dcs=0` and `[SHELL] DESKTOP_RESTORED app=EXTM28.EXE clean=1`, and exit the desktop cleanly (`[QUAL64] DESKTOP_SESSION_DONE clean=1`).

## 4. Disposable `\QUAL\` Staging, Untouched `\APEX\` & Recorded Evidence

- **Staging & inventory hash discipline:** Qualification fixtures (`W6LIFE.EXE`, `W6CHLD.EXE`, `W6GRND.EXE`, `W6FLT.EXE`) are staged strictly under `\QUAL\` on a **disposable copy** of the immutable RC disk template. `\APEX\` (`14` files) must remain **100% untouched**, verified by full pre/post inventory SHA-256 hash diffs alongside immutable RC bundle SHA-256 checks and `fsck.fat` verification.
- **Verified BGA WO 6 runs:**
  - **M45 (`38534d6`, merged at `104667f`):** [RC Run `49544491695`](https://github.com/SEASONINREVERSES/paragon-os/actions/runs/49544491695) **PASS** (all 3 sections satisfied on BGA).
  - **M46 RC (`5ddd3d4`, open PR #2):** [RC Run `49858132059`](https://github.com/SEASONINREVERSES/paragon-os/actions/runs/49858132059) **PASS** (`rc-qualification-artifacts-v0.4.5` / `wo6_lifecycle_report.json`: `apex_unchanged=true`, `14` `\APEX\` files untouched, `pre_pool_live=post_pool_live=19568`, `W6FLT.EXE` `CR2=0x1000`, Start-menu delta `48,706` px, `\APEX\EXTM28.EXE` clean exit `extm28_clean_exit=true`, `desktop_restored_clean=true`, `desktop_session_done_clean=true`).
- **Distinction from unreleased `M46-T05` (`virtio-gpu` 2D, Run `49866969791`, `f76d811`):** `M46-T05` ran `W6LIFE.EXE` + `W6FLT.EXE` (`CR2=0x1000`, `baseline_pool_live=19568`) and verified same-boot Start-menu delta (`50,466` px) on `virtio-gpu-pci` 2D, but did **not** launch and close independent app `\APEX\EXTM28.EXE` on `virtio-gpu`. Full Section 3 independent post-fault app launch & clean exit on `virtio-gpu` is therefore currently **`unverified`** and kept strictly distinct from the passing BGA RC WO 6 result.
