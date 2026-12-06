# Apex OS

Clean-room MIT **AMD64** NT-inspired OS in C/ASM with PE32+ DLLs (`KERNEL32`/`MSVCRT`/`USER32`/`GDI32`), desktop-launched Ring 3 bitmap GUI apps & controls, blocking sync & stdio pipes, writable strict-8.3 FAT32, unmodified upstream C utilities (`xxd`, `zlib` `minigzip`, `md4c` `md2html`), negative-path/lifecycle hardening, archival i386 preservation, and automated QMP/`fsck.fat` CI (`https://github.com/SEASONINREVERSES/apex-os`).

> **Phase goal (`v0.3.0` – `v0.4.0`):** Boot AMD64, launch an external Ring 3 application from the desktop, interact with multiple windows, process data through child utilities, save the result, and reopen it after reboot—with independent CI verification, negative-path hardening, and archival preservation of the deprecated standalone i386 kernel.

## Current Status & Versioning

- **Working tree version:** **`0.4.1`** — **Milestone 30.1 Interactive Desktop Polish Candidate** (*planned roadmap deviation* before M31, untagged pending live CI qualification). Builds on the CI-qualified `v0.4.0` baseline (`26a8cb7`) with full PS/2 modifier & chord tracking (`Shift`/`CapsLock`/`Ctrl`/`Alt`/`Super`/`F1`–`F12`), system shortcuts (`Win`/`Ctrl+Esc`, `Alt+Tab`, `Alt+F4`, `Ctrl+Alt+Del`, `Shift+F10`/`Menu`), double-buffered 6-item right-click desktop context menu, live CMOS RTC analog/digital Clock & stopwatch (`apps/clock_app.c`), clickable release taskbar `HH:MM` UTC chip, `clock` serial command, and `tools/publish_v041_release.sh` (keeping `tools/publish_v040_release.sh` intact). See `docs/RELEASE_NOTES_v0.4.1.md` and `docs/ROADMAP.md`.
- **Latest verified CI baseline (M30 `v0.4.0` candidate):** commit **`26a8cb7`** ([CI Run #93](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47656629110) / [job](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47656629110/job/146104446313) — **`31` passed, `2` skipped, `0` failed**; `3m 47s` job / `3m 51s` workflow; `9` artifacts incl. `11.5 MB` `m30-release-bundle`; `M30-T03` archival repo `SEASONINREVERSES/apex-os-i386` verified live; prior initial M30 candidate `ebf019b` [Run #92](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47649768873) `31/2/0`).
- **Verified M29 RC1 baseline:** **`v0.4.0-rc1`** (commit `1a9725d`, [CI Run #91](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47635646610) / [job](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47635646610/job/146038055725) — **`28` passed, `2` skipped** manual-dispatch i386 steps, **`0` failed**; job `3m 35s`, workflow `3m 40s`, `[CHECK_PE64_IMPORTS] PASS (15 image(s), 648 imports resolved cleanly)`, `[M29_PASS] sentinel=64:978576E4 missing=6 utils=6 pipes=4 bounds=24 leak_rc=7 fault_rc=C0000005 cycles=5/5 leaks=0`, `[M29_FSCK] PASS (75 files, 457/3828 clusters)`, `0` leaks, `7` uploaded artifacts).
- **Previous M28 baseline:** **`v0.3.5-m28`** (commit `4421aa4`, [CI Run #87](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47623642065/job/146000082684) — `26/2/0`, `3m 5s` job / `3m 8s` workflow).
- **Prior verified baselines:** `v0.3.4-m27` (`eaffab9`, [Run #84](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47594243951/job/145907414005), `25/1/0`), `v0.3.3-m26` (`37fbf62`, [Run #79](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47577476149/job/145853999553), `23/1/0`), `v0.3.2-m25` (`2c5e846`, [Run #75](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47555551138/job/145784847620#step:41:1), `21/1/0`), `v0.3.1-m24` (`dd49763`, [Run #72](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47546778262/job/145757052359), `20/1/0`), `v0.3.0-m23` (`f64f32d`, [Run #71](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47539760515/job/145735136798), `19/1/0`), `v0.2.39-m22` (`f1b8414`, [Run #70](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47535333407)), and frozen i386 baseline `v0.2.38c` (`42b154e`, [Run #69](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47526285424/job/145693444952), `17/17`, `2m 57s`).

## Architecture & Four-Tier Support Matrix

**AMD64 (`x86_64`) is the sole actively developed kernel target** (`ARCH ?= amd64`). The standalone **i386 (`x86-32`) kernel is officially deprecated** in this repository.

| Tier | Scope | Details |
| :--- | :--- | :--- |
| **Supported & tested** | **AMD64 kernel & `331`-export PE32+ compatibility runtime** | Desktop-launched **APEX DOC STUDIO** (`EXTM28.EXE`), unmodified upstream `XXD.EXE` / `MINIGZIP.EXE` / `MD2HTML.EXE`, M1–M29 regression & negative-path hardening suites (`15` audited MinGW-w64 images), host 64-bit ASan+UBSan & `-m32` shared/PE32 parser checks. |
| **Deprecated & preserved separately** | **Standalone i386 (`x86-32`) kernel** | Preserved immutably at tag **`i386-freeze-v0.2.38c`** (commit `42b154e`, [CI Run #69](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47526285424/job/145693444952)) and exported as a separate **archival** repository (`SEASONINREVERSES/apex-os-i386` via `tools/export_i386_preservation_repo.sh`). `make ARCH=i386` build-only smoke remains through `v0.4.0`; automatic `qemu-system-i386` boots are retired (manual `workflow_dispatch` only). Later i386-related commits on `main` are **not** part of the frozen baseline. Zero i386 source files deleted in `v0.4.0`. |
| **Planned, not currently supported** | **32-bit PE32 user-mode apps on AMD64** | Architecture & feasibility plan published in `docs/PE32_ON_AMD64_COMPATIBILITY_PLAN.md`. Core PE32 assets (`public/include/apex_pe.h`, `base/ntos/mm/pe.c`, `tools/host_pe32test.c`, `tools/mkpe32.py`) and `-m32` host tests are actively retained. **Working PE32 execution is not part of `v0.4.0`.** |
| **Outside this milestone** | **Drivers & broad Windows compatibility** | 32-bit kernel-mode drivers (`.sys`), arbitrary unmodified Windows binaries, `ucrtbase.dll`, Wine/Qt runtimes, SMP/APIC, AHCI/NVMe DMA, live TCP/IP workloads, FAT32 LFN, multiple drive letters, named sync objects/pipes, overlapped I/O, TLS callbacks, and Ring 3 `.pdata`/`.xdata` SEH unwinding. |

## Capabilities

- **AMD64 Long Mode kernel (`4` ASM + `45` C = `49` sources):** 4-level PML4 paging, strict W^X, `EFER.NXE`, `1 MiB` kernel pool (`POOL64_SIZE`), atomic `Mm64ProtectUserRegion`, rollback/PT reclamation, preemptive & blocking Ring 3 scheduler (`FXSAVE`/`FXRSTOR`, per-thread `TEB64` `IA32_GS_BASE`, `sti; hlt; cli` idle halt, FIFO wakeups, `Rip -= 2` pipe syscall restart, deadlock detection), `32`-slot sync objects (`Event`/`Mutex`/`Semaphore`), IRQL spinlocks, dual-CR3 child processes, `2,048 B` binary-clean anonymous `stdin`/`stdout`/`stderr` pipes, `APEX_TRY` + `ProbeForRead`/`ProbeForWrite` user-pointer guards returning `STATUS_ACCESS_VIOLATION` (`ERROR_NOACCESS=998`) for non-NULL invalid/kernel VAs, isolated Ring 3 fault termination (`0xC0000005`) with full handle/GDI/page reclamation, full-volume strict-8.3 writable FAT32 (depth `<= 8`, dual `FAT1`/`FAT2` + rollback, FSInfo sync, create/remove dir, delete, rename/move, seek/append/truncate, per-process CWD, `8` find handles), PS/2 keyboard (`IRQ1`, incl. `0xE0` nav) + mouse (`IRQ12`) input routing, Shadow SSDT64 bitmap/clipping GDI pools (`32` DCs, `16` 32-bpp DIBs, `16` `HRGN`s, `BitBlt`), and interactive desktop shell external launcher with pre/post leak accounting.
- **PE32+ compatibility DLLs (`331` unique exports, zero new exports in M28 or M29):** `KERNEL32.DLL` (`108`), `MSVCRT.DLL` (`159`; `2 MiB` heap arena), `USER32.DLL` (`42`; pure Ring 3 `WS_CHILD` tree and built-in `BUTTON`/`EDIT`/`LISTBOX`/`STATIC` controls, zero `KeUserModeCallback`, no cross-import on `GDI32.DLL`), `GDI32.DLL` (`22`; strictly stateless 2-section `.text` + `.edata` PE).
- **Pinned unmodified upstream C utilities (`3` total, zero source patches):**
  - `XXD.EXE` — `vim/vim` `v9.1.1616` (`src/xxd/xxd.c`, Vim License)
  - `MINIGZIP.EXE` — `madler/zlib` `v1.3.2` (`test/minigzip.c` + 15 root `.c`, zlib License)
  - `MD2HTML.EXE` — `mity/md4c` `v0.6.0` (CommonMark 0.31.2 + GFM, MIT License)
- **External MinGW-w64 PE32+ test targets (`15` audited by `tools/check_pe64_imports.py`):** `EXTHELLO`–`EXTM27`, `EXTM28.EXE` (**APEX DOC STUDIO** desktop-launched workflow), plus `EXTM29.EXE` & `EXTM29L.EXE` (M29 negative-path, pointer-boundary, leak-on-exit, fault-containment & `5x` lifecycle hardening suite).
- **Automated CI verification:** Native host tests (64-bit ASan+UBSan + `-m32` `host_ldrtest`/`host_ldrfuzz` `20,000` ops + `host_pe32test`), `isa-debug-exit` QEMU boots, rootless `fsck.fat`/`mcopy` disk checks, native host `gcc` byte-for-byte reference oracles, headless QMP `screendump` PPM P6 pixel verification, and **`182/182`** total negative mutation self-tests (`173/173` automatic on every `main` push/PR + `9/9` i386 on manual `workflow_dispatch`).

## Quick Start (Ubuntu x86_64)

Install build and runtime dependencies:

    sudo apt-get install -y gcc-multilib gcc-mingw-w64-x86-64 nasm mtools \
      grub-pc-bin xorriso qemu-system-x86 python3 python3-pil \
      fonts-dejavu-core dosfstools

Fetch pinned, unmodified upstream C utilities (`XXD.EXE`, `MINIGZIP.EXE`, `MD2HTML.EXE`):

    bash tools/fetch_m16_xxd.sh
    bash tools/fetch_m27_utils.sh

Build AMD64 (default) and run native Stage-1 host checks (including `-m32` PE32/loader tests):

    make host-check
    make all

Boot AMD64 in QEMU (headless or graphical):

    bash tools/build_and_boot_amd64.sh
    bash tools/build_and_boot_amd64_gui.sh

Reproduce or export the deprecated frozen i386 baseline (`i386-freeze-v0.2.38c`, `42b154e`):

    bash tools/verify_i386_freeze.sh i386-freeze-v0.2.38c
    bash tools/export_i386_preservation_repo.sh --dry-run

## Key Documentation

- `docs/QUICKSTART.md` — Download, verify, boot, and run **APEX DOC STUDIO** in QEMU
- `docs/ARCHITECTURE.md` — High-level AMD64 kernel, PE32+ subsystem, storage, graphics, and boot modes
- `docs/RELEASE_CHECKLIST_v0.4.0.md` — Milestone 30 qualification matrix (`M30-T01`–`M30-T14`) and open release blockers
- `docs/RELEASE_PROCESS.md` — Bundle build, exact-media qualification, tagging, and prerelease SHA-256 parity process
- `docs/TROUBLESHOOTING.md` — Common QEMU issues, diagnostics, and explicit `v0.4.0` limitations
- `docs/DOCS_INDEX.md` — Full categorized index of all repository documentation
- `docs/RELEASE_NOTES_v0.4.1.md` — `v0.4.1` (M30.1) interactive desktop polish release notes (candidate until tagged)
- `docs/RELEASE_NOTES_v0.4.0.md` — `v0.4.0` developer preview release notes (CI-qualified at `26a8cb7`, Run #93)
- `docs/RELEASE_HARDENING_M29_POLICY.md` — Milestone 29 negative-path, pointer-boundary, lifecycle reclamation expected-result catalog & unsupported-behavior list
- `docs/PE32_ON_AMD64_COMPATIBILITY_PLAN.md` — Architecture & feasibility plan for future 32-bit PE32 execution on AMD64 (post-`v0.4.0`)
- `docs/I386_SHARED_CODE_AUDIT.md` — Refreshed 4-bucket shared-code audit with keep/remove/defer decisions & PE32 retention table
- `docs/I386_FREEZE_BASELINE.md` — Official i386 deprecation record, frozen baseline (`i386-freeze-v0.2.38c`, `42b154e`, Run #69), and archival export instructions
- `docs/CI_POLICY.md` — M29/M30 / `v0.4.0` CI matrix, `182/182` automated/manual negative self-tests, and planned M31 criteria
- `docs/STATUS.md` — Component maturity matrix separating implemented, verified (through Run #91), and published status
- `docs/ROADMAP.md` — Complete M1–M29 history and post-`v0.4.0` outlook
- `docs/EXTERNAL_COMPATIBILITY_TARGET.md` — Historical M11 record reconciled against `v0.4.0-rc1`
- `docs/DESKTOP_EXTERNAL_APP_M28_POLICY.md` — Integrated desktop **APEX DOC STUDIO** workflow acceptance specification

## License

Clean-room code is licensed under the MIT License. See `THIRD_PARTY_LICENSES.md` for third-party font, icon, and utility attribution.
