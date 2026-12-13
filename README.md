# Apex OS / Ape X

Clean-room MIT **AMD64** NT-inspired OS in C/ASM with PE32+ DLLs (`KERNEL32`/`MSVCRT`/`USER32`/`GDI32`), desktop-launched Ring 3 bitmap GUI apps & controls, interactive desktop polish (PS/2 key combos, right-click context menu, live CMOS RTC clock), blocking sync & stdio pipes, writable strict-8.3 FAT32, unmodified upstream C utilities (`xxd`, `zlib` `minigzip`, `md4c` `md2html`), negative-path/lifecycle hardening, archival i386 preservation, 3-tier CI, and automated QMP/`fsck.fat` verification (`https://github.com/SEASONINREVERSES/apex-os`).

> **Active roadmap (`M31` – `M42`, through `0.5.0`):** Controlled ReactOS-first development pinned at upstream revision **`9425bc517909906e8299c99653e2558c618a48bd`** (`docs/REUSE_POLICY.md`) delivering a shared NT-oriented driver foundation, software-rendered GDI/USER display stack, writable `ext2`, networking/sockets, basic full-duplex audio, exercised Wine DLL integration, a qualified Windows-targeted Qt Widgets application, and a graphical installer with independent boot.

## Current Status & Versioning

- **Active filesystems:** **FAT32** (runtime/user partition) and **ext2** (sole supported bootable root partition). Milestone 40 exFAT integration was shelved indefinitely and removed from the active tree on `2026-12-13` UTC (`2026-12-12` PST) per owner decision, in favor of integrating **ext3** at an undetermined future date.

- **Latest verified CI baseline (`v0.4.1` — Milestone 30.1 Interactive Desktop Polish):** commit **`8853b08`** ([CI Run #94](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47659446191) / [job](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47659446191/job/146113366360) — **`31` passed, `2` skipped, `0` failed**; `3m 59s` job / `4m 4s` workflow; M30.1 step `23s`; `9` artifacts incl. `11.5 MB` `m30-release-bundle`). Untagged until published via `tools/publish_v041_release.sh`. See `docs/RELEASE_NOTES_v0.4.1.md` for verified SHA-256 digests.
- **Active housekeeping (`M31` — Baseline, 3-Tier CI & Reuse Controls):** `VERSION` is intentionally held at **`0.4.1`** (zero `.c`/`.h`/`.S`/`Makefile` changes) pending confirmation of `v0.4.1` tagging before bumping to `0.4.2`. Adds `third_party/UPSTREAM_MANIFEST.json`, `tools/verify_m31_reuse_controls.py` (`8/8` negative self-tests, raising totals to **`190/190`**), `tools/fetch_reactos_pin.sh`, `.github/workflows/nightly.yml`, `.github/workflows/release-candidate.yml`, and the 9-area kernel infrastructure audit (`docs/M31_BASELINE_REPORT.md`, `docs/INFRA_INVENTORY_M31.md`).
- **Preceding verified baselines:**
  - `v0.4.0` M30 (`26a8cb7`): [Run #93](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47656629110) (`31/2/0`, `3m 47s` job / `3m 51s` wf; `M30-T03` archive `SEASONINREVERSES/apex-os-i386` verified live; initial `ebf019b` [Run #92](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47649768873) `31/2/0`).
  - `v0.4.0-rc1` M29 (`1a9725d`): [Run #91](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47635646610) (`28/2/0`, `15` images / `648` imports, sentinel `64:978576E4`).
  - `v0.3.5-m28` (`4421aa4`, [Run #87](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47623642065/job/146000082684), `26/2/0`), `v0.3.4-m27` (`eaffab9`, [Run #84](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47594243951/job/145907414005), `25/1/0`), `v0.3.3-m26` (`37fbf62`, [Run #79](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47577476149/job/145853999553), `23/1/0`), `v0.3.2-m25` (`2c5e846`, [Run #75](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47555551138/job/145784847620#step:41:1), `21/1/0`), `v0.3.1-m24` (`dd49763`, [Run #72](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47546778262/job/145757052359), `20/1/0`), `v0.3.0-m23` (`f64f32d`, [Run #71](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47539760515/job/145735136798), `19/1/0`), `v0.2.39-m22` (`f1b8414`, [Run #70](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47535333407)), and frozen i386 baseline `v0.2.38c` (`42b154e`, [Run #69](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47526285424/job/145693444952), `17/17`, `2m 57s`).

## Architecture & Four-Tier Support Matrix

**AMD64 (`x86_64`) is the sole actively developed kernel target** (`ARCH ?= amd64`). The standalone **i386 (`x86-32`) kernel is officially deprecated** in this repository.

| Tier | Scope | Details |
| :--- | :--- | :--- |
| **Supported & tested** | **AMD64 kernel & `331`-export PE32+ compatibility runtime** | Desktop-launched **APEX DOC STUDIO** (`EXTM28.EXE`), double-buffered compositor, PS/2 key combos/context menu/CMOS RTC Clock, unmodified upstream `XXD.EXE` / `MINIGZIP.EXE` / `MD2HTML.EXE`, M1–M30.1 regression & hardening suites (`15` audited MinGW-w64 images), host 64-bit ASan+UBSan & `-m32` shared/PE32 parser checks. |
| **Deprecated & preserved separately** | **Standalone i386 (`x86-32`) kernel** | Preserved immutably at tag **`i386-freeze-v0.2.38c`** (commit `42b154e`, [CI Run #69](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47526285424/job/145693444952)) and live-verified in [`SEASONINREVERSES/apex-os-i386`](https://github.com/SEASONINREVERSES/apex-os-i386) (`M30-T03 PASS`). `make ARCH=i386` build-only smoke remains active under Option 2; automatic `qemu-system-i386` boots stay manual `workflow_dispatch` only. Zero i386 source files deleted. |
| **Planned (`0.5.0` & future)** | **NT driver foundation (`M32`–`M42`) & future PE32-on-AMD64** | Controlled ReactOS-first `0.5.0` roadmap (`docs/ROADMAP.md`, `docs/REUSE_POLICY.md`), plus post-`v0.4.x` 32-bit PE32 user-mode app plan (`docs/PE32_ON_AMD64_COMPATIBILITY_PLAN.md`; `apex_pe.h`, `base/ntos/mm/pe.c`, `host_pe32test.c`, and `-m32` checks retained). |
| **Out of scope (`0.5.0`)** | **Legacy/unsupported paths** | 32-bit kernel-mode drivers (`.sys`), Linux-driver translation shims, hybrid-kernel experiments, and unverified arbitrary Windows application claims. |

## Capabilities

- **AMD64 Long Mode kernel (`4` ASM + `45` C = `49` sources):** 4-level PML4 paging, strict W^X, `EFER.NXE`, `1 MiB` kernel pool (`POOL64_SIZE`), atomic `Mm64ProtectUserRegion`, rollback/PT reclamation, preemptive & blocking Ring 3 scheduler (`FXSAVE`/`FXRSTOR`, per-thread `TEB64` `IA32_GS_BASE`, `sti; hlt; cli` idle halt, FIFO wakeups, `Rip -= 2` pipe syscall restart, deadlock detection), `32`-slot sync objects (`Event`/`Mutex`/`Semaphore`), IRQL spinlocks, dual-CR3 child processes, `2,048 B` binary-clean anonymous `stdin`/`stdout`/`stderr` pipes, `APEX_TRY` + `ProbeForRead`/`ProbeForWrite` user-pointer guards (`ERROR_NOACCESS=998`), isolated Ring 3 fault termination (`0xC0000005`) with full resource reclamation, full-volume strict-8.3 writable FAT32 (depth `<= 8`, dual `FAT1`/`FAT2` + rollback, FSInfo sync, CWD, `8` find handles), PS/2 keyboard (`IRQ1`, modifiers/chords/`F1`–`F12`/`0xE0` nav) + mouse (`IRQ12`) with IRQ locking, double-buffered desktop compositor with right-click context menu & live MC146818 CMOS RTC Clock (`apps/clock_app.c`), Shadow SSDT64 bitmap/clipping GDI pools (`32` DCs, `16` 32-bpp DIBs, `16` `HRGN`s, `BitBlt`), and interactive desktop external launcher with leak accounting.
- **PE32+ compatibility DLLs (`331` unique exports, zero new exports in M28–M31):** `KERNEL32.DLL` (`108`), `MSVCRT.DLL` (`159`; `2 MiB` heap arena), `USER32.DLL` (`42`; pure Ring 3 `WS_CHILD` tree and built-in `BUTTON`/`EDIT`/`LISTBOX`/`STATIC` controls, zero `KeUserModeCallback`, no cross-import on `GDI32.DLL`), `GDI32.DLL` (`22`; strictly stateless 2-section `.text` + `.edata` PE).
- **Pinned unmodified upstream C utilities (`3` total, zero source patches):**
  - `XXD.EXE` — `vim/vim` `v9.1.1616` (`src/xxd/xxd.c`, Vim License)
  - `MINIGZIP.EXE` — `madler/zlib` `v1.3.2` (`test/minigzip.c` + 15 root `.c`, zlib License)
  - `MD2HTML.EXE` — `mity/md4c` `v0.6.0` (CommonMark 0.31.2 + GFM, MIT License)
- **External MinGW-w64 PE32+ test targets (`15` audited by `tools/check_pe64_imports.py`):** `EXTHELLO`–`EXTM27`, `EXTM28.EXE` (**APEX DOC STUDIO**), plus `EXTM29.EXE` & `EXTM29L.EXE` (negative-path, pointer-boundary, leak-on-exit, fault-containment & `5x` lifecycle suite).
- **3-Tier Automated CI Verification:** Fast Gate (`ci.yml`), Nightly (`nightly.yml`, incl. `M31-T04` clean double-build SHA-256 check), and Release Candidate (`release-candidate.yml`). Runs native host tests (64-bit ASan+UBSan incl. `host_m32test`, `host_m33test`, `host_m34test`, `host_m35test`, `host_m36test`, `host_m37test` + `-m32` `host_ldrtest`/`host_ldrfuzz` `20,000` ops + `host_pe32test`), M31 reuse/license/sentinel gate, `isa-debug-exit` QEMU boots (incl. M32 driver foundation & unmodified ReactOS `null.c` self-test), rootless `fsck.fat`/`mcopy`, host `gcc` byte-for-byte oracles, headless QMP `screendump` PPM P6 pixel verification, and **`262/262`** total negative mutation self-tests (**`253/253`** automatic on every `main` push/PR + `9/9` manual i386 dispatch).

## Quick Start (Ubuntu x86_64)

Install build and runtime dependencies:

    sudo apt-get install -y gcc-multilib gcc-mingw-w64-x86-64 nasm mtools       dosfstools e2fsprogs grub-pc-bin xorriso qemu-system-x86 python3       python3-pil python3-yaml fonts-dejavu-core adwaita-icon-theme       zlib1g-dev curl

Fetch pinned, unmodified upstream C utilities (`XXD.EXE`, `MINIGZIP.EXE`, `MD2HTML.EXE`):

    bash tools/fetch_m16_xxd.sh
    bash tools/fetch_m27_utils.sh

Verify M31 upstream reuse controls, ReactOS pin, and M29 sentinel:

    python3 -B tools/verify_m31_reuse_controls.py --self-test
    python3 -B tools/verify_m31_reuse_controls.py --repo-root .

Build AMD64 (default) and run native Stage-1 host checks:

    make host-check
    make all

Boot AMD64 in QEMU (headless or graphical):

    bash tools/build_and_boot_amd64.sh
    bash tools/build_and_boot_amd64_gui.sh

Reproduce or export the deprecated frozen i386 baseline (`i386-freeze-v0.2.38c`, `42b154e`):

    bash tools/verify_i386_freeze.sh i386-freeze-v0.2.38c
    bash tools/export_i386_preservation_repo.sh --dry-run

## Key Documentation

- `docs/M34_STORAGE_EXT2_DESIGN.md` — M34 7-row storage & writable `ext2` (`> 4 GiB`) contract & ReactOS audit
- `docs/M34_MILESTONE_REPORT.md` — M34 milestone report & `M34-T01`–`T11` verification matrix
- `docs/M35_RUNTIME_LOADER_CFG_DESIGN.md` — M35 7-row runtime, loader & transactional registry contract
- `docs/M35_MILESTONE_REPORT.md` — M35 milestone report & `M35-T01`–`T10` verification matrix
- `docs/M36_NETWORK_SOCKETS_DESIGN.md` — M36 7-row e1000/IPv4/ARP/ICMP/DHCPv4/DNS/UDP/TCP contract & audit
- `docs/M36_MILESTONE_REPORT.md` — M36 milestone report & `M36-T01`–`T10` verification matrix
- `docs/M37_AUDIO_FULL_DUPLEX_DESIGN.md` — M37 7-row AC'97 full-duplex audio & PCM mixer contract
- `docs/M37_MILESTONE_REPORT.md` — M37 milestone report & `M37-T01`–`T10` verification matrix
- `docs/M33_GDI_USER_DESIGN.md` — M33 7-row GDI/USER & software display contract & ReactOS candidate audit
- `docs/M33_MILESTONE_REPORT.md` — M33 milestone report & `M33-T01`–`T12` verification matrix
- `docs/M32_DRIVER_FOUNDATION_DESIGN.md` — M32 7-row shared-interface contract & 8-step ReactOS candidate audit
- `docs/M32_MILESTONE_REPORT.md` — M32 milestone report & `M32-T01`–`T26` verification matrix
- `docs/M31_BASELINE_REPORT.md` — Formal 10-point M31 baseline & exit report (`M31-T01`–`T06`, Run #97 `066c02f`)
- `docs/REUSE_POLICY.md` — 8-step ReactOS-first reuse policy (`9425bc517909906e8299c99653e2558c618a48bd`), license conflict matrix & 7-row contract template
- `docs/UPSTREAM_INVENTORY.md` — M31.2 upstream candidate inventory & provenance tracking (`third_party/UPSTREAM_MANIFEST.json`)
- `docs/INFRA_INVENTORY_M31.md` — M31.3 9-area NT driver/kernel infrastructure baseline audit
- `docs/QUALIFICATION_PROFILES.md` — M31.4 QEMU VM profiles, hardware/NIC/audio shortlist, early Wine/Qt targets
- `docs/ROADMAP.md` — Complete M1–M30.1 verified history and active `M31`–`M42` (`0.5.0`) work order
- `docs/CI_POLICY.md` — 3-tier CI architecture (`ci.yml`, `nightly.yml`, `release-candidate.yml`), `M31-T03` test registry & `262/262` negative self-tests
- `docs/STATUS.md` — Component maturity matrix separating implemented, verified (Run #94, `8853b08`), and published status
- `docs/RELEASE_NOTES_v0.4.1.md` — `v0.4.1` (M30.1) release notes with verified Run #94 SHA-256 digests (untagged)
- `docs/RELEASE_NOTES_v0.4.0.md` — `v0.4.0` (M30) release notes (CI-qualified at `26a8cb7`, Run #93)
- `docs/QUICKSTART.md` — Download, verify, boot, and run **APEX DOC STUDIO** in QEMU
- `docs/ARCHITECTURE.md` — High-level AMD64 kernel, PE32+ subsystem, storage, graphics, and boot modes
- `docs/DOCS_INDEX.md` — Full categorized index of all repository documentation

## License

Clean-room Apex OS code is licensed under the MIT License. See `THIRD_PARTY_LICENSES.md` for active third-party attribution and `docs/REUSE_POLICY.md` for licensing prerequisites governing future ReactOS (`GPL-2.0-or-later`), Wine (`LGPL-2.1-or-later`), and Qt (`LGPL-3.0-only`) integration.
