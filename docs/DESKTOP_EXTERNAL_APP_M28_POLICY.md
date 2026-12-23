# Paragon OS Milestone 28 Policy: Desktop-Launched External Application Workflow & i386 CI Checkpoint (`v0.3.5-m28`)

This policy specifies the bounded contracts, failure semantics, window-isolation guarantees, independent verification rules, and formal **i386 CI smoke reassessment decision** for **Milestone 28 (`v0.3.5-m28`)**.

## 1. Objective & Scope

Milestone 28 closes the gap between command-line-invoked Ring 3 tests (`extm20`/`extm21`/`extm23`/`extm26`) and the primary `v0.3.0`–`v0.4.0` phase goal:

> Boot AMD64, launch an external compiled Ring 3 GUI application (`\APEX\EXTM28.EXE`) **directly from the interactive desktop shell (`shell/desktop.c`)** via real PS/2 mouse clicks, interact with its pure Ring 3 controls and DIB-backed visual preview, process a fixture document through **unmodified** upstream child utilities (`MD2HTML.EXE`, `MINIGZIP.EXE`, `XXD.EXE`) over blocking `stdin`/`stdout`/`stderr` pipes, save the outputs to persistent strict-8.3 FAT32 (`C:\M28\*`), recover cleanly from both child-utility and missing-executable errors, return cleanly to the live desktop shell with zero leaks, cold-reboot against the mutated disk, re-launch `\APEX\EXTM28.EXE` from the desktop shell, reopen and verify the saved outputs on screen, and exit with independent CI verification.

Zero new PE32+ DLL exports are required (`331` unique exports unchanged: `KERNEL32.DLL` `108`, `MSVCRT.DLL` `159`, `USER32.DLL` `42`, `GDI32.DLL` `22` strictly 2 PE sections `.text` + `.edata`). Zero `KeUserModeCallback` re-entrancy is introduced. Zero upstream C utility source files are modified.

## 2. Desktop Shell External Launcher Contract

1. **Architecture-agnostic registration hook (`public/include/apex_win32k.h`, `shell/desktop.c`):**
   - `ShellRegisterExternalLauncher(APEX_SHELL_LAUNCH_FN fn)` registers the architecture-specific external executable runner without deleting or `#ifdef`-stripping i386 code.
   - On `amd64`, `KiSystemStartup64()` registers `shell_launch_external_pe64` backed by `launch_disk_pe64_ex`.
   - On `i386` (frozen at `i386-freeze-v0.2.38c`), no launcher is registered; `ShellLaunchExternalApp()` logs `[SHELL_LAUNCH_ERR]` and returns `STATUS_NOT_SUPPORTED` (`0xC00000BB`).
2. **Closed-desktop pixel invariance (`windows/core/win32k.c`):**
   - The `8` existing desktop shortcut icons remain unmodified so all `480,000` closed-desktop baseline pixels (`800x600x32`) stay bit-for-bit identical for M20, M21, M23, and M26 regression gates.
   - The Start menu (closed at boot) expands from `6` to `8` entries (`mx=4, mw=210, mh=234, my=336`, row pitch `28`, item height `22`):
     - `0`: `File Explorer`
     - `1`: `Control Panel`
     - `2`: `Notepad`
     - `3`: `Calculator`
     - `4`: `Regedit`
     - `5`: `Doc Studio (PE64)` -> launches `\APEX\EXTM28.EXE`
     - `6`: `Probe Missing App` -> launches `\APEX\NOAPP.EXE` (negative error-recovery probe)
     - `7`: `Exit to Serial` -> cleanly closes desktop windows and returns to serial prompt
3. **Interrupt-buffered input determinism (`oobe_gui.c`, `shell/desktop.c`):**
   - Both OOBE welcome/logon screens and the main desktop shell loop drain `Ps2PopMouseEvent()` and `Ps2PopKeyEvent()` in strict IRQ sequence order (`Ps2PeekNextInputKind()`) rather than relying solely on transient `INPUT_STATE` snapshots, so rapid PS/2 press+release clicks injected via QMP `input-send-event` are never dropped between `hlt` ticks.
   - Redraws occur only when dirty (state/cursor/window change), keeping QEMU TCG execution fast and predictable.
   - Mouse cursor position is preserved across external app entry and exit (only flushed of stale pending queue packets, never forcibly warped mid-session).
4. **Parent-shell window isolation & active-window restoration:**
   - Kernel desktop shell windows (`w_exp` at `40,40,360,170` and `w_tsk` at `420,60,330,170`) live in `win32k.c`'s `g_Windows[]` table and are **not** registered in `arch64.c`'s Ring 3 `g_GuiWnds64[]` table.
   - On Ring 3 process exit, `Win32k64QueryLastProcessGdiLeaks()` and `gui64_cleanup_proc()` inspect and reclaim **only** windows/DIBs/DCs/brushes/regions owned by the exiting Ring 3 process (`g_GuiWnds64`), leaving `w_exp` and `w_tsk` alive and undisturbed.
   - Before invoking `ShellLaunchExternalApp()`, `shell/desktop.c` closes the Start menu, saves `saved_active = Win32kGetActiveWindow()`, and recomposites the desktop. On return, it restores `Win32kSetActiveWindow(saved_active)`, ensures `IF=1` (`sti`), and recomposites the live desktop.

## 3. Bounded Resource & Failure Semantics

Every external launch snapshots kernel counters before and after execution:

| Resource | Pre/Post Check | Leak Failure Handling |
| :--- | :--- | :--- |
| Physical memory pages | `Mm64GetActivePages()` delta `== 0` | Mark `clean=0`, log exact `pg_delta`, fail `ci-exit` (`35`) |
| Win32k active windows | `Win32kGetActiveWindowCount()` `wn_after == wn_before` (`2->2`) | Mark `clean=0`, log `wnd_cnt=before->after` |
| Ring 3 GUI objects | `win=0 brush=0 dc=0 bmp=0 rgn=0` via `Win32k64QueryLastProcessGdiLeaks` | Kernel reclaims any leaked child objects, marks `clean=0` |
| File & find handles | `Ps64QueryResourceCounts` `files` delta `== 0`, `Ps64QueryActiveFindCount` `== 0` | Reclaimed by `ps64_release_proc_handles`, marks `clean=0` |
| Pipes, child procs, sync | `pipes==0`, `procs==0`, `sync==0` | Reclaimed at process exit, marks `clean=0` |

### Required Failure & Error-Recovery Paths

1. **Missing executable from desktop shell (`\APEX\NOAPP.EXE`):**
   - `Fat32ReadWholeFile()` returns a non-success `NTSTATUS` (`STATUS_OBJECT_NAME_NOT_FOUND`) without entering Ring 3.
   - Shell emits `[SHELL_LAUNCH_ERR] path=\APEX\NOAPP.EXE status=0x... leaks=0`.
   - Shell displays `"ERR: \\APEX\\NOAPP.EXE NOT FOUND"` in `w_exp` status line 3, keeps desktop windows responsive, preserves `0` leaks, and emits `[SHELL] DESKTOP_ERR_RECOVERED app=NOAPP.EXE leaks=0`.
   - This expected negative path does **not** poison `clean=1` when `leaks == 0`.
2. **Child utility error inside `EXTM28.EXE` (`Bad Input` button):**
   - Runs unmodified `\APEX\MD2HTML.EXE \M28\MISSING.MD` with redirected `stdout`/`stderr` pipes.
   - Asserts non-zero exit code (`rc=1`) and non-empty diagnostic on `stderr` (`Cannot open`).
   - Closes all pipe/thread/process handles cleanly (`0` leaks), paints the **crimson** error swatch (`#DC2838`), keeps the GUI event loop alive, and emits `[EXTM28_NEG] rc=1 stderr_len=... leaks=0`.
3. **Oversized or unreadable saved files on Boot 2 (`Reopen Saved` button):**
   - `EXTM28.EXE` enforces static bounded buffers (`20,480 B` max for `DOC.HTM`/`DOC.GZ`, `4,096 B` max for `HDR.HEX`, `256 B` max for `NOTE.TXT`, `1,024 B` max for `STATE.TXT`).
   - Any missing file, truncated read, overflow, tag mismatch, or IEEE CRC-32 mismatch against `STATE.TXT` sets the crimson error swatch, logs `[EXTM28_FAIL]`, and exits non-zero.
4. **Blocking pipe concurrency (`> 2,048 B` kernel pipe buffer):**
   - All child pipeline stages (`MD2HTML.EXE` `3,225 B -> 4,915 B`, `MINIGZIP.EXE -c -6` `4,915 B -> 2,086 B`, `MINIGZIP.EXE -d -c` `2,086 B -> 4,915 B`, `XXD.EXE -l 48` `4,915 B -> 204 B`) run dedicated `CreateThread` `stdin`-writer and `stderr`-drain workers concurrently with parent `stdout` drain so blocking writes above the `2,048 B` pipe buffer never deadlock.

## 4. Persistent Artifact Schema (`C:\M28\*`, Strict 8.3)

| File | Producer | Expected Bytes | Verification Oracle |
| :--- | :--- | ---: | :--- |
| `C:\M28\DOC.HTM` | `MD2HTML.EXE --github` on `\APEX\M27DOC.MD` (`3,225 B`) | `4,915` | Native host `gcc` `md2html --github` SHA-256 identity |
| `C:\M28\DOC.GZ` | `MINIGZIP.EXE -c -6` piped from `DOC.HTM` | `2,086` | Native host `gcc` `minigzip -DOS_CODE=10` SHA-256 identity + `gzip.decompress` == `DOC.HTM` + single-byte offset `9` diff (`0x0A` vs `0x03`) |
| `C:\M28\HDR.HEX` | `XXD.EXE -l 48` piped from round-tripped `DOC.HTM` | `204` | Native host `gcc` `xxd -l 48` SHA-256 identity |
| `C:\M28\NOTE.TXT` | `EXTM28.EXE` user `LISTBOX` preset + `EDIT` typed tag | exact | Exact match `preset=1 tag=m28ok\n` (`19 B`) |
| `C:\M28\STATE.TXT` | `EXTM28.EXE` size + IEEE CRC-32 manifest | exact | Parsed & cross-checked against actual file sizes and `zlib.crc32()` on both Boot 2 and host |

## 5. Independent Non-Tautological Verification Gates

1. **Static PE32+ import audit:** `tools/check_pe64_imports.py` verifies `EXTM28.EXE` alongside the existing `12` external images (`13` images total).
2. **Dual-boot QMP PPM screendump harness (`tools/run_m28_qmp.py`):**
   - Operates on a temporary copy of `build/amd64/apex_disk64.img` (preserving the original disk).
   - **Boot 1:** `gui` -> skip OOBE (`esc`) -> click Logon -> capture `frame0` desktop baseline -> click `APEX` Start button (`frame1`, `> 20,000` changed px) -> click `Doc Studio (PE64)` (`frame2`, steel-blue `IDLE` swatch `#285898`, dark-slate stage badges, `LISTBOX` row 0 `#1C64D0`) -> click `LISTBOX` row 1 + click `EDIT` + type `m28ok` via synchronous QMP `input-send-event` + click `Run Pipeline` (`frame3`, teal `PROCESSED` swatch `#10B890`, all 3 stage badges emerald `#20C858`, `LISTBOX` row 1 `#1C64D0`, non-zero `EDIT` text pixel delta) -> click `Save C:\M28` (`frame4`, emerald `SAVED` swatch `#20C858`) -> click `Bad Input` (`frame5`, crimson `ERROR` swatch `#DC2838`) -> click window `[X]` (`frame6`, **full-frame `800x600` cursor-aware bit-exact match vs `frame0`**) -> Start -> `Probe Missing App` (`frame6b`, pixel delta in `w_exp` confirming live error recovery) -> Start -> `Exit to Serial` -> `ci-exit` (`33`).
   - **Boot 2 (fresh kernel boot against the mutated disk):** `gui` -> skip OOBE -> click Logon -> capture `frame7_base` -> Start -> click `Doc Studio (PE64)` -> click `Reopen Saved` (`frame7`, gold `REOPENED` swatch `#F0B818`, all 3 stage badges emerald, `EDIT` repopulated pixel delta) -> click pure Ring 3 `Close` button (`frame8`, **full-frame `800x600` cursor-aware bit-exact match vs `frame7_base`**) -> Start -> `Exit to Serial` -> `ci-exit` (`33`).
   - **Disk integrity & host oracles:** Rootless `fsck.fat -n` on MBR partition 1 (`offset=1048576`), `mcopy` extraction of all `5` `C:\M28\*` files, and byte-for-byte SHA-256 verification against native host `gcc` builds of pinned `md4c`, `zlib`, and `xxd`.
   - **Negative self-test (`--self-test`):** Rejects `10/10` synthetic PPM & oracle mutations.
3. **Serial log verifier (`tools/verify_qemu_log.sh --m28` / `--m28-self-test`):**
   - Verifies Boot 1 + Boot 2 telemetry markers, zero leaks, cross-boot CRC parity, expected `[SHELL_LAUNCH_ERR]`, and rejects `10/10` synthetic log mutations.

## 6. Mandatory i386 CI Smoke Reassessment Decision (`docs/CI_POLICY.md` §4)

Milestone 28 marks the scheduled reassessment checkpoint after **5 consecutive green AMD64 milestones** following M22 (`i386-freeze-v0.2.38c`, `42b154e`, Run #69):

| Run | Milestone | Commit | `make ARCH=i386` | `qemu-system-i386` (3 boots) | Shared Bugs Caught by `qemu-system-i386` |
| :--- | :--- | :--- | ---: | ---: | ---: |
| Run #71 | M23 (`v0.3.0-m23`) | `f64f32d` | Pass | Pass | `0` |
| Run #72 | M24 (`v0.3.1-m24`) | `dd49763` | Pass | Pass | `0` |
| Run #75 | M25 (`v0.3.2-m25`) | `2c5e846` | Pass (`4s`) | Pass (`56s`) | `0` |
| Run #79 | M26 (`v0.3.3-m26`) | `37fbf62` | Pass | Pass | `0` |
| Run #84 | M27 (`v0.3.4-m27`) | `eaffab9` | Pass (`5s`) | Pass (`56s` = `24.5%` of `3m 49s` job) | `0` |

**Adopted transition: Option 2 — Build-only i386 smoke on `main`:**
- **Retained on every `main` push/PR:** `make ARCH=i386` (`5s`, catches header/prototype drift across all `39` shared C files) and `-m32` `host_ldrtest`/`host_ldrfuzz` (`20,000` ops) + `host_pe32test`.
- **Retired from automatic `main` push/PR CI:** `qemu-system-i386` 3-boot runtime step (`56s` saved per run, creating CI time budget for M28 dual-boot desktop QMP and M29 `10x` fresh-disk acceptance). The step is gated behind manual `workflow_dispatch` (`verify_i386_freeze_tag == true`), alongside `tools/verify_i386_freeze.sh i386-freeze-v0.2.38c`.
- **Zero i386 source files deleted.**
- **Same-commit disclosure compliance:** `README.md`, `docs/STATUS.md`, and `docs/CI_POLICY.md` are updated in this same commit to state explicitly that current `main` is still compile-checked (`make ARCH=i386`) and `-m32` host-tested, is **no longer automatically booted on `qemu-system-i386` on `main`**, and `i386-freeze-v0.2.38c` (`42b154e`, Run #69) is the last verified boot baseline for i386.
