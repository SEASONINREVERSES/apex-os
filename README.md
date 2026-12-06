# Apex OS

Clean-room MIT AMD64-first NT-inspired OS in C/ASM with PE32+ DLLs (`KERNEL32`/`MSVCRT`/`USER32`/`GDI32`), desktop-launched Ring 3 bitmap GUI apps & controls, blocking sync & stdio pipes, writable strict-8.3 FAT32, unmodified upstream C utilities (`xxd`, `zlib` `minigzip`, `md4c` `md2html`), frozen i386 baseline, and automated QMP/`fsck.fat` CI (`https://github.com/SEASONINREVERSES/apex-os`).

> **Phase goal (`v0.3.0` – `v0.4.0`):** Boot AMD64, launch an external Ring 3 application from the desktop, interact with multiple windows, process data through child utilities, save the result, and reopen it after reboot—with independent CI verification.

## Current Status & Versioning

- **Working tree version:** `v0.3.5-m28` — **Milestone 28** (desktop-launched external application workflow + mandatory i386 CI smoke reassessment checkpoint: launches `\APEX\EXTM28.EXE` — **APEX DOC STUDIO** — directly from the interactive desktop shell `Start` menu via real PS/2 mouse clicks after `gui` -> OOBE `esc` -> Winlogon click; exercises pure Ring 3 controls `STATIC`/`LISTBOX`/`EDIT`/`BUTTON` and two top-down 32-bpp DIB previews, orchestrates unmodified upstream child utilities `MD2HTML.EXE`, `MINIGZIP.EXE`, and `XXD.EXE` over blocking `stdin`/`stdout`/`stderr` pipes `> 2,048 B`, persists `5` strict-8.3 files under `C:\M28\*` (`DOC.HTM`, `DOC.GZ`, `HDR.HEX`, `NOTE.TXT`, `STATE.TXT`), tests negative recovery inside both the app (`Bad Input` -> `MD2HTML.EXE \M28\MISSING.MD`) and the desktop shell (`Probe Missing App` -> `\APEX\NOAPP.EXE`), restores the live desktop bit-exact across `800x600` (cursor-aware) with `0` leaks, and verifies cold-boot **Boot 2** relaunch, reopen, CRC-32 parity, pure Ring 3 `Close` button teardown, `12` QMP PPM P6 screendumps, `fsck.fat -n`, and native host `gcc` byte-for-byte oracles). **Also executes the scheduled M28 i386 CI smoke reassessment checkpoint (Option 2 — build-only smoke on `main`).** Pending live M28 CI run until pushed.
- **Latest verified CI baseline:** **`v0.3.4-m27`** (commit `eaffab9`, [CI Run #84](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47594243951/job/145907414005) — `25` passed, `1` skipped optional manual-dispatch freeze-tag check, `0` failed; workflow `3m 53s`, job `3m 49s`, Step 21 M27 oracle verifier `6s`, `[CHECK_PE64_IMPORTS] PASS (12 image(s), 540 imports resolved cleanly)`, `11/11` guest FAT32 artifacts matching native host `gcc` oracles byte-for-byte, `fsck.fat 4.2` clean `70 files, 433/3828 clusters` with `13.26 MiB` free, `5` artifacts), following **`v0.3.3-m26`** (`37fbf62`, [CI Run #79](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47577476149/job/145853999553), `23/1/0`, `3m 50s` wf / `3m 47s` job), **`v0.3.2-m25`** (`2c5e846`, [CI Run #75](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47555551138/job/145784847620#step:41:1), `21/1/0`, `2m 58s`), **`v0.3.1-m24`** (`dd49763`, [CI Run #72](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47546778262/job/145757052359), `20/1/0`, `3m 15s`), **`v0.3.0-m23`** (`f64f32d`, [CI Run #71](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47539760515/job/145735136798), `19/1/0`, `3m 13s`), **`v0.2.39-m22`** (`f1b8414`, [CI Run #70](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47535333407)), and **`v0.2.38c`** (`42b154e`, [CI Run #69](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47526285424/job/145693444952), `17/17`, `2m 57s`).
- **Frozen i386 reference:** Annotated tag **`i386-freeze-v0.2.38c`** (branch `i386-frozen`, commit `42b154e`).

## Architecture & Support Policy

- **AMD64 (`x86_64`) is the primary target** and default build configuration (`ARCH ?= amd64`) for all new features, external Win32/CRT/GUI compatibility work, and release acceptance.
- **i386 (`x86-32`) is frozen** at tag **`i386-freeze-v0.2.38c`** (`42b154e`). New features and AMD64 parity are **not** promised on i386, and current `main` may diverge from the frozen snapshot.
- **i386 CI disclosure (Option 2, effective `v0.3.5-m28`):** Current `main` is still compile-checked on every push/PR (`make ARCH=i386`) and `-m32` host-tested (`host_ldrtest`/`host_ldrfuzz` `20,000` ops + `host_pe32test`), but **current `main` is no longer automatically booted on `qemu-system-i386` in CI**. After `5` consecutive green AMD64 milestones (M23–M27) with `0` shared-code defects caught by `qemu-system-i386` (~`56s` / `24.5%` of job runtime), the `qemu-system-i386` 3-boot step is gated behind manual `workflow_dispatch` (`verify_i386_freeze_tag: true`). **`i386-freeze-v0.2.38c` (`42b154e`, [CI Run #69](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47526285424/job/145693444952)) is the last verified boot baseline for i386.** Zero i386 source files have been deleted (`docs/CI_POLICY.md`, `docs/DESKTOP_EXTERNAL_APP_M28_POLICY.md`).
- **32-bit application support on AMD64 (WOW64)** is a separate decision and remains **deferred / undecided**.
- **i386 fix policy:** On `i386-frozen`, only verified security fixes, upstream toolchain reproduction fixes, and baseline documentation corrections are accepted.

## Capabilities

- **AMD64 Long Mode kernel (`4` ASM + `44` C = `48` sources):** 4-level PML4 paging, strict W^X, `EFER.NXE` enforcement, `1 MiB` kernel pool (`POOL64_SIZE`), atomic `Mm64ProtectUserRegion`, rollback/page-table reclamation, preemptive & blocking Ring 3 scheduler (`FXSAVE`/`FXRSTOR`, per-thread `TEB64` `IA32_GS_BASE`, `sti; hlt; cli` idle halt, FIFO wakeups, `Rip -= 2` pipe syscall restart, deadlock detection), bounded sync objects (`32` Event/Mutex/Semaphore slots, atomic `bWaitAll`, abandoned mutex tracking), IRQL spinlocks, isolated dual-CR3 child processes, `2,048 B` binary-clean kernel anonymous `stdin`/`stdout`/`stderr` pipes, full-volume strict-8.3 writable FAT32 (subdirectories up to depth `8`, dual `FAT1`/`FAT2` + rollback, FSInfo sectors `1` & `7`, create/remove dir, delete, rename & cross-dir move updating `..`, seek/append/truncate, per-process CWD & inheritance, `8` bounded find handles), PS/2 keyboard (`IRQ1`, incl. `0xE0` arrows/Home/End/PgUp/PgDn/Delete) + mouse (`IRQ12`) ring-buffered input routing, Shadow SSDT64 bitmap/clipping GDI pools (`32` DCs, `16` 32-bpp DIB/compatible bitmaps up to `4 MiB` each / `8 MiB` per process, `16` rectangular `HRGN`s, `BitBlt`, clipped text/blit occlusion), and interactive desktop shell external PE32+ launcher hook (`ShellRegisterExternalLauncher` / `ShellLaunchExternalApp`) with pre/post leak accounting.
- **PE32+ compatibility DLLs (`331` unique exports, zero new exports in `v0.3.5-m28`):** `KERNEL32.DLL` (`108`), `MSVCRT.DLL` (`159`; `2 MiB` heap arena), `USER32.DLL` (`42`; pure Ring 3 `WS_CHILD` tree and built-in `BUTTON`/`EDIT`/`LISTBOX`/`STATIC` controls, zero `KeUserModeCallback`, no cross-import on `GDI32.DLL`), `GDI32.DLL` (`22`; strictly stateless 2-section `.text` + `.edata` PE).
- **Pinned unmodified upstream C utilities (`3` total, zero source patches):**
  - `XXD.EXE` — `vim/vim` `v9.1.1616` (`src/xxd/xxd.c`, Vim License)
  - `MINIGZIP.EXE` — `madler/zlib` `v1.3.2` (`test/minigzip.c` + 15 root `.c`, zlib License)
  - `MD2HTML.EXE` — `mity/md4c` `v0.6.0` (CommonMark 0.31.2 + GFM, MIT License)
- **External MinGW-w64 PE32+ test targets (`13` checked by `tools/check_pe64_imports.py`):** `EXTHELLO.EXE`, `EXTM12.EXE`, `EXTCKSUM.EXE`, `EXTM17.EXE`, `EXTM18.EXE`, `EXTM19.EXE` + `EXTM19C.EXE`, `EXTM20.EXE`, `EXTM21.EXE` (hardened `XXD.EXE` + pipe + FAT32 + GUI workflow), `EXTM23.EXE` (dual-window PS/2 routing & occlusion), `EXTM24.EXE` + `EXTM24C.EXE` (blocking sync & stdio pipes), `EXTM25.EXE` + `EXTM25C.EXE` (FAT32 namespace & CRT file ops), `EXTM26.EXE` (offscreen memory DCs, DIBs, `BitBlt`, `HRGN` clipping, pure Ring 3 controls — verified Run #79), `EXTM27.EXE` (3-utility suite exercising `MD2HTML.EXE`, `MINIGZIP.EXE`, `XXD.EXE`, `11/11` host `gcc` oracle parity — verified Run #84), and `EXTM28.EXE` *(M28: **APEX DOC STUDIO** launched from the desktop shell Start menu, chaining `MD2HTML.EXE`/`MINIGZIP.EXE`/`XXD.EXE`, saving `5` files in `C:\M28\*`, verifying negative recovery & Boot 2 reopen, `0` leaks)*.
- **Shared executive & kernel subsystems (`39` C sources):** FAT32, TJF journaled FS (`USA` fixup, torn-write detection, ARIES WAL), Security Reference Monitor (DACL/SACL), registry hive (`SYSTEM.HIV`), LPC/OB/IO, BGA `800x600x32` linear framebuffer + `win32k` compositor (`8`-item Start menu), `13` built-in kernel-linked app entrypoints.
- **Automated CI verification:** Native host tests (64-bit ASan+UBSan + `-m32` `lib/apex_ldr/ldr.c` `20,000`-op fuzzer), `isa-debug-exit` QEMU boots, rootless `fsck.fat`/`mcopy` SHA-256 disk checks, independent native host `gcc` byte-for-byte reference oracles (`tools/verify_m27_oracles.py`, `tools/run_m28_qmp.py`), serial-synced headless QMP `screendump` PPM P6 pixel verification, and **`139/139`** total negative log/PPM/oracle mutation self-tests (`130/130` automatic on every `main` push/PR + `9/9` i386 on manual `workflow_dispatch`).

## Roadmap (`v0.3.0` – `v0.4.0` Targets)

Versions below are acceptance targets, not claims of implementation (`docs/ROADMAP.md`):

| Milestone | Target | Main Outcome |
| :--- | :--- | :--- |
| **M23** | `v0.3.0` | Interactive external GUI input and window routing *(verified, Run #71)* |
| **M24** | `v0.3.1` | Blocking synchronization and complete console redirection *(verified, Run #72)* |
| **M25** | `v0.3.2` | Practical filesystem namespace and file operations *(verified, Run #75)* |
| **M26** | `v0.3.3` | Bitmap-backed GUI rendering and reusable controls *(verified, Run #79)* |
| **M27** | `v0.3.4` | Broader, independently verified third-party utility compatibility *(verified, Run #84)* |
| **M28** | `v0.3.5` | Desktop-launched external application workflow + i386 CI checkpoint *(implemented, pending CI)* |
| **M29** | `v0.4.0` | Integrated acceptance, failure recovery, and release hardening |

## Quick Start (Ubuntu x86_64)

Install build and runtime dependencies:

    sudo apt-get install -y gcc-multilib gcc-mingw-w64-x86-64 nasm mtools \
      grub-pc-bin xorriso qemu-system-x86 python3 python3-pil \
      fonts-dejavu-core dosfstools

Fetch pinned, unmodified upstream C utilities (`XXD.EXE`, `MINIGZIP.EXE`, `MD2HTML.EXE`):

    bash tools/fetch_m16_xxd.sh
    bash tools/fetch_m27_utils.sh

Build AMD64 (default) and run native Stage-1 host checks:

    make host-check
    make all

Boot AMD64 in QEMU (headless or graphical):

    bash tools/build_and_boot_amd64.sh
    bash tools/build_and_boot_amd64_gui.sh

Reproduce the frozen i386 baseline from a clean detached git worktree:

    bash tools/verify_i386_freeze.sh i386-freeze-v0.2.38c

## Key Documentation

- `docs/STATUS.md` — Component maturity matrix, CI evidence, and export/test counts
- `docs/ROADMAP.md` — Reconciled M1–M27 history and `v0.3.0`–`v0.4.0` interactive platform roadmap
- `docs/DESKTOP_EXTERNAL_APP_M28_POLICY.md` — Milestone 28 desktop launcher contract, window isolation, leak accounting, dual-boot QMP/oracle gates, and Option 2 i386 CI reassessment decision
- `docs/THIRD_PARTY_UTILITIES_M27_POLICY.md` — Milestone 27 pinned upstream utility sourcing, SHA-256 verification, zero-patch policy, failure semantics, and host `gcc` oracle rules
- `docs/GUI_BITMAP_CONTROLS_POLICY.md` — Milestone 26 offscreen memory DCs, 32-bpp `BI_RGB` DIB/bitmap bounds, `BitBlt`, `HRGN` clipping, and pure Ring 3 child controls policy
- `docs/FILESYSTEM_NAMESPACE_POLICY.md` — Milestone 25 strict-8.3 FAT32 namespace, CWD, seek/truncate/append, rename/move, enumeration, rollback, and `MSVCRT` buffering policy
- `docs/SYNC_AND_CONSOLE_REDIR_POLICY.md` — Milestone 24 blocking scheduler, sync object bounds, locking order, and `stdin`/`stdout`/`stderr` redirection policy
- `docs/GUI_INPUT_ROUTING_POLICY.md` — Milestone 23 PS/2 mouse/keyboard routing, z-order, occlusion, and failure semantics
- `docs/I386_FREEZE_BASELINE.md` — Frozen i386 baseline record (`i386-freeze-v0.2.38c`, `42b154e`, Run #69)
- `docs/CI_POLICY.md` — Required vs. manual-dispatch CI checks, negative self-test inventory, and Option 2 i386 transition record
- `docs/I386_SHARED_CODE_AUDIT.md` — File-by-file shared vs. architecture-specific dependency audit
- `docs/INTEGRATED_WORKFLOW_POLICY.md` — Hardened M21/M22 integrated `XXD.EXE` + pipe + FAT32 + GUI workflow policy

## License

Clean-room code is licensed under the MIT License. See `THIRD_PARTY_LICENSES.md` for third-party font, icon, and utility attribution.
