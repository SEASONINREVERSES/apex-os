# Apex OS / Ape X

MIT-licensed **AMD64** NT-oriented OS in C/ASM (original Apex OS code; source-informed components follow repository provenance tracking and are not labeled clean-room) with PE32+ DLLs (`KERNEL32`/`MSVCRT`/`USER32`/`GDI32`), desktop-launched Ring 3 bitmap GUI apps & controls, interactive desktop polish (PS/2 key combos, right-click context menu, live CMOS RTC clock), blocking sync & stdio pipes, writable strict-8.3 **FAT32** (runtime/user partition) and writable **ext2** (sole supported bootable root partition), unmodified GNU GRUB `2.14` (`GPL-3.0-or-later`) independent boot staging, unmodified ReactOS `null.c` (`GPL-2.0-or-later`) proof port, unmodified upstream C utilities (`xxd`, `zlib` `minigzip`, `md4c` `md2html`), interactive graphical installer wizard, QEMU RTL8139 networking and playback-only Intel ICH AC'97 audio qualification, negative-path/lifecycle hardening, archival i386 preservation, 3-tier CI, and automated QMP/`fsck.fat`/`e2fsck` verification (`https://github.com/SEASONINREVERSES/apex-os`).

> **Active milestone (`M44` — retargeted to `v0.4.5`; `v0.5.0` deferred):** Controlled ReactOS-first development pinned at upstream revision **`9425bc517909906e8299c99653e2558c618a48bd`** (`docs/REUSE_POLICY.md`). **M44** closes out release readiness for **`v0.4.5`** (independent ISO-detached FAT32/ext2 install & boot via unmodified GNU GRUB `2.14`, interactive QMP installer qualification, QEMU RTL8139 networking incl. 8 KiB RX ring-wrap hardening, playback-only Intel ICH AC'97 audio, parameterized release audit, and reconciled provenance/docs). **`v0.5.0` is deferred** until genuine upstream Qt (`libqapex` QPA plugin) and genuine upstream Wine / Win32 NT PE64 compatibility layers are operational (see `docs/M44_CAPABILITY_MATRIX.md`).

## Current Status & Versioning

- **Active filesystems:** **FAT32** (runtime/user partition) and **ext2** (sole supported bootable root partition). Milestone 40 exFAT integration was **shelved indefinitely and removed** from the active tree on `2026-12-13` UTC (`2026-12-12` PST, commit `d17fef7`, CI guard `exfat=SHELVED_REMOVED`) per owner decision, in favor of integrating **ext3** at an undetermined future date (out of scope for `v0.4.5`).
- **Status boundary (`Implemented` vs. `Tested` vs. `Qualified` vs. `Published` vs. `Deferred`):**
  - **Published GitHub pre-releases:**
    - **`v0.4.1`** (M30.1 Interactive Desktop Polish) — annotated tag `a271b4af` → commit **`8853b08`**, published **`2026-12-06T15:05:33Z`** ([CI Run #94](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47659446191) / [job](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47659446191/job/146113366360), **`31` passed, `2` skipped, `0` failed**; `docs/RELEASE_NOTES_v0.4.1.md`).
    - **`v0.4.0`** (M30 Release Polish) — annotated tag `f2110e7d` → commit **`ebf019b`**, published **`2026-12-06T13:01:38Z`** (initial [Run #92](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47649768873) `31/2/0`; GUI flicker-fix candidate `26a8cb7`, [Run #93](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47656629110) `31/2/0`, `M30-T03` archive `SEASONINREVERSES/apex-os-i386` verified live).
    - **`i386-freeze-v0.2.38c`** (deprecated frozen standalone i386 baseline) — annotated tag `1f68fac8` → commit **`42b154e`** ([CI Run #69](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47526285424/job/145693444952), `17/17`, `2m 57s`).
  - **Implemented & CI/RC-qualified on branch `m44-release-readiness` (unpublished — `VERSION=0.4.1` Phase A pre-version evidence kept strictly distinct from `VERSION=0.4.5` Phase B candidate runs):**
    - Commits 1–1c (`c699440`, M44-03/05): [Run #121](https://github.com/SEASONINREVERSES/apex-os/actions/runs/48916094841) (`44/2/0`).
    - Commits 2–2c (`572d9e0`, M44-06 interactive GUI installer QMP, 5 scenarios / 16 PNGs): [Run #124](https://github.com/SEASONINREVERSES/apex-os/actions/runs/48932607741) (`46/2/0`).
    - Task D Checkpoint 1 (`6285ccd`, unmodified GNU GRUB `2.14` OpenPGP primary-key verification + stage extract + transplant check): [Run #130](https://github.com/SEASONINREVERSES/apex-os/actions/runs/49045576810) (`50/2/0`).
    - Commit 3 (`b24e5ec`, M44-04 independent 3-VM ISO-detached boot E2E, 5/5 M28 SHA-256 parity, `fsck.fat`/`e2fsck`): [Run #134](https://github.com/SEASONINREVERSES/apex-os/actions/runs/49052112228) (`52/2/0` API).
    - exFAT removal (`d17fef7`, `exfat=SHELVED_REMOVED`): [Run #135](https://github.com/SEASONINREVERSES/apex-os/actions/runs/49054998074) (`51/2/0` API).
    - Commit 4 (`8a54932`, M44-08 QEMU RTL8139 network + M44-09 playback-only Intel ICH AC'97 audio): [Run #138](https://github.com/SEASONINREVERSES/apex-os/actions/runs/49116186875) (`53/2/0` API, `15` images / `649` imports, `M31_REUSE`: `active=6, candidates=12, imported_candidates=1, sentinel=OK`, `elf_phys_end=0x0067A204`).
    - Commit 5 → 5b (`0f4ca07` failed predecessor [Run #139](https://github.com/SEASONINREVERSES/apex-os/actions/runs/49119449204) `48/6/1` on `ASSET_VER_RE` → `6b8a45c` **[Run #140](https://github.com/SEASONINREVERSES/apex-os/actions/runs/49162031099) PASS** `53/2/0` API, `elf_phys_end=0x0067B204`, `c_scanned=85`, `VERSION=0.4.1`, Phase A closeout): bounded RTL8139 RX ring fix (`RCR` `0x0000008FU` → `0x0000000FU`, `WRAP=0`, modulo-8192 `uint32_t` reader arithmetic) + `18 × 500 B` UDP ring-boundary-crossing regression (`wrap_idx=13`, `start_off=7740`, `end_off=100`, `post_wrap_ok=4`, `31 TX / 26 RX` parity), M44-07 capability matrix, M44-10 Qt/Wine scope clarification & `docs/CREDITS.md`, M44-11 parameterized `tools/verify_m43_release_audit.py`, M44-12 provenance reconciliation, M44-13 live CI summary refresh, and M44-14 doc reconciliation + draft `v0.4.5` release notes/closeout report. Phase A accepted on handoff evidence by GPT-6.2 Sol (`2026-12-13`).
    - **Phase B (`VERSION=0.4.5`, COMPLETE & ACCEPTED — `a43c44f` → `3f562b1`, `2026-12-13` UTC):** Bumped `VERSION` and `public/include/apex_types.h` to `0.4.5`, parameterized bundle/qualification harnesses and CI workflows, and wired cached OpenPGP-verified GNU GRUB `2.14` into `release-candidate.yml` (predecessor `a43c44f`: [CI Run #141](https://github.com/SEASONINREVERSES/apex-os/actions/runs/49163966229) PASS `53/2/0`, failed [RC Run #4](https://github.com/SEASONINREVERSES/apex-os/actions/runs/49163969297) `13/6/1` step 12 fixed at `3f562b1`). Designated artifact-producing commit **`3f562b184a11a08fe08ff64e948ea20438e1b1ef`** passed **[RC Run #5](https://github.com/SEASONINREVERSES/apex-os/actions/runs/49166917593) (`20/0/0` API, sole designated candidate bundle `rc-release-bundle-v0.4.5`)** and **[CI Run #142](https://github.com/SEASONINREVERSES/apex-os/actions/runs/49166920501) (`53/2/0` API, 4-way byte-identical kernel ELF `68a62d49...`; full ISO not claimed byte-identical)**. Accepted on reported evidence by **GPT-6.2 Sol (`2026-12-13`)** with recommendation **`GO WITH OWNER-APPROVED LIMITATIONS`**. **Phase D (`2026-12-14` UTC):** Doc-only finalization verified by normal `ci.yml` (no RC rebuild), retaining `3f562b1` / RC Run #5. **FINALIZED — UNPUBLISHED (awaiting separate Phase E owner decision for merge, tag, and GitHub Release publication).**
  - **Deferred to `v0.5.0` / future releases:** Genuine upstream Qt (`libqapex` QPA plugin and/or Windows x64 Qt PE execution), genuine upstream Wine DLL binaries (`wine_dll_m38.c` and frozen `qt_widgets_m39.c` are internal Apex-native C11 prototypes, not upstream libraries), audio capture / full-duplex audio, hardware e1000 / on-wire DHCPv4 / DNS / Internet networking, `ext3`, and 32-bit PE32 user-mode apps on AMD64.
- **Earlier verified baselines:** `v0.4.0-rc1` M29 (`1a9725d`, [Run #91](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47635646610), `28/2/0`), `v0.3.5-m28` (`4421aa4`, [Run #87](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47623642065/job/146000082684), `26/2/0`), `v0.3.4-m27` (`eaffab9`, [Run #84](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47594243951/job/145907414005), `25/1/0`), `v0.3.3-m26` (`37fbf62`, [Run #79](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47577476149/job/145853999553), `23/1/0`), `v0.3.2-m25` (`2c5e846`, [Run #75](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47555551138/job/145784847620#step:41:1), `21/1/0`), `v0.3.1-m24` (`dd49763`, [Run #72](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47546778262/job/145757052359), `20/1/0`), `v0.3.0-m23` (`f64f32d`, [Run #71](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47539760515/job/145735136798), `19/1/0`), and `v0.2.39-m22` (`f1b8414`, [Run #70](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47535333407)).

## Architecture & Four-Tier Support Matrix

**AMD64 (`x86_64`) is the sole actively developed kernel target** (`ARCH ?= amd64`). The standalone **i386 (`x86-32`) kernel is officially deprecated** in this repository.

| Tier | Scope | Details |
| :--- | :--- | :--- |
| **Supported & tested (`v0.4.5` target)** | **AMD64 kernel, `331`-export PE32+ runtime, FAT32/ext2 & QEMU M44 gates** | Desktop-launched **APEX DOC STUDIO** (`EXTM28.EXE`), double-buffered compositor, PS/2 key combos/context menu/CMOS RTC Clock, unmodified upstream `XXD.EXE` / `MINIGZIP.EXE` / `MD2HTML.EXE`, unmodified GNU GRUB `2.14` independent boot (`FAT32` + `ext2`), interactive GUI installer (`M44-06` QMP), isolated-peer QEMU RTL8139 networking (`M44-08`), playback-only QEMU Intel ICH AC'97 audio (`M44-09`), `15` audited MinGW-w64 images (`649` imports), host 64-bit ASan+UBSan & `-m32` shared/PE32 checks. |
| **Deprecated & preserved separately** | **Standalone i386 (`x86-32`) kernel** | Preserved immutably at tag **`i386-freeze-v0.2.38c`** (commit `42b154e`, [CI Run #69](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47526285424/job/145693444952)) and live-verified in [`SEASONINREVERSES/apex-os-i386`](https://github.com/SEASONINREVERSES/apex-os-i386) (`M30-T03 PASS`). `make ARCH=i386` build-only smoke remains active under Option 2; automatic `qemu-system-i386` boots stay manual `workflow_dispatch` only. Zero i386 source files deleted. |
| **Deferred (`v0.5.0` & future)** | **Upstream Qt/Wine, full-duplex audio, `ext3`, PE32-on-AMD64** | Genuine upstream Qt (`libqapex` QPA plugin) and Windows x64 Qt PE execution, genuine upstream Wine DLL binaries, audio capture/full-duplex, e1000 / on-wire DHCPv4 / DNS / Internet networking, `ext3` filesystem support, and 32-bit PE32 user-mode app execution on AMD64 (`docs/PE32_ON_AMD64_COMPATIBILITY_PLAN.md`; `apex_pe.h`, `base/ntos/mm/pe.c`, `host_pe32test.c`, and `-m32` checks retained). |
| **Shelved / Out of scope** | **Unsupported paths** | **exFAT** (shelved indefinitely and removed at `d17fef7`, `exfat=SHELVED_REMOVED`), 32-bit kernel-mode drivers (`.sys`), Linux-driver translation shims, hybrid-kernel experiments, bare-metal hardware guarantees, and unverified arbitrary Windows application claims. |

## Capabilities

- **AMD64 Long Mode kernel (`85` scanned C units across `base/`, `drivers/`, `windows/`, `lib/`, `net/`):** 4-level PML4 paging, strict W^X, `EFER.NXE`, `1 MiB` kernel pool (`POOL64_SIZE`), ELF physical end verified `< 0x00800000`, atomic `Mm64ProtectUserRegion`, rollback/PT reclamation, preemptive & blocking Ring 3 scheduler (`FXSAVE`/`FXRSTOR`, per-thread `TEB64` `IA32_GS_BASE`, `sti; hlt; cli` idle halt, FIFO wakeups, `Rip -= 2` pipe syscall restart, deadlock detection), `32`-slot sync objects (`Event`/`Mutex`/`Semaphore`), IRQL spinlocks, dual-CR3 child processes, `2,048 B` binary-clean anonymous `stdin`/`stdout`/`stderr` pipes, `APEX_TRY` + `ProbeForRead`/`ProbeForWrite` user-pointer guards (`ERROR_NOACCESS=998`), isolated Ring 3 fault termination (`0xC0000005`) with full resource reclamation, full-volume strict-8.3 writable **FAT32** (depth `<= 8`, dual `FAT1`/`FAT2` + rollback, FSInfo sync, CWD, `8` find handles), writable **ext2** (sole supported bootable root partition), M32 NT-oriented driver foundation + unmodified ReactOS `null.c` proof port, M33 software GDI/USER (`gdi_surf.c`, `user_wm.c`), M41/M42 `ext2`-only installation engine & 6-page graphical installer wizard with official `Ape X` logo (`0x9C3D7EE6`), QEMU RTL8139 (`0x10EC:0x8139`) isolated-peer networking (with `WRAP=0` `RCR=0x0000000F` modulo-8192 RX ring handling), QEMU Intel ICH AC'97 (`0x8086:0x2415`) playback-only audio (48 kHz stereo `S16_LE`), PS/2 keyboard (`IRQ1`, modifiers/chords/`F1`–`F12`/`0xE0` nav) + mouse (`IRQ12`) with IRQ locking, double-buffered desktop compositor with right-click context menu & live MC146818 CMOS RTC Clock (`apps/clock_app.c`), Shadow SSDT64 bitmap/clipping GDI pools (`32` DCs, `16` 32-bpp DIBs, `16` `HRGN`s, `BitBlt`), and interactive desktop external launcher with leak accounting.
- **PE32+ compatibility DLLs (`331` unique exports):** `KERNEL32.DLL` (`108`), `MSVCRT.DLL` (`159`; `2 MiB` heap arena), `USER32.DLL` (`42`; pure Ring 3 `WS_CHILD` tree and built-in `BUTTON`/`EDIT`/`LISTBOX`/`STATIC` controls, zero `KeUserModeCallback`, no cross-import on `GDI32.DLL`), `GDI32.DLL` (`22`; strictly stateless 2-section `.text` + `.edata` PE). Internal Apex-native C11 prototypes `lib/apex_compat/wine_dll_m38.c` and frozen `lib/apex_compat/qt_widgets_m39.c` are **not** upstream Wine DLL binaries or upstream Qt libraries.
- **Pinned unmodified upstream components (`6` active entries in `third_party/UPSTREAM_MANIFEST.json` + `1` imported candidate):**
  - `XXD.EXE` — `vim/vim` `v9.1.1616` (`src/xxd/xxd.c`, Vim License)
  - `MINIGZIP.EXE` — `madler/zlib` `v1.3.2` (`test/minigzip.c` + 15 root `.c`, zlib License)
  - `MD2HTML.EXE` — `mity/md4c` `v0.6.0` (CommonMark 0.31.2 + GFM, MIT License)
  - **GNU GRUB `2.14`** — unmodified `grub-2.14.tar.xz` (`GPL-3.0-or-later`, SHA-256 + OpenPGP primary-key verified) for independent `i386-pc` FAT32/ext2 installed boot
  - **DejaVu Fonts** & **Adwaita Icon Theme** (pinned distribution assets)
  - **ReactOS `null.c`** — unmodified proof-port candidate (`GPL-2.0-or-later`, ReactOS pin `9425bc517909906e8299c99653e2558c618a48bd`)
- **External MinGW-w64 PE32+ test targets (`15` audited by `tools/check_pe64_imports.py`, `649` imports resolved cleanly):** `EXTHELLO`–`EXTM27`, `EXTM28.EXE` (**APEX DOC STUDIO**), plus `EXTM29.EXE` & `EXTM29L.EXE` (negative-path, pointer-boundary, leak-on-exit, fault-containment & `5x` lifecycle suite).
- **3-Tier Automated CI Verification:** Fast Gate (`ci.yml`), Nightly (`nightly.yml`, incl. `M31-T04` clean double-build SHA-256 check), and Release Candidate (`release-candidate.yml`). Runs native host tests (64-bit ASan+UBSan incl. `host_m32test`–`host_m39test`, `host_m41test`, `host_m42test` + `-m32` `host_ldrtest`/`host_ldrfuzz` `20,000` ops + `host_pe32test`), M31 reuse/license/sentinel gate, parameterized `tools/verify_m43_release_audit.py` (`--expected-version`, `apex_types.h`, `--require-elf`, `exfat=SHELVED_REMOVED`, release notes & SHA-256 bundle check), `isa-debug-exit` QEMU boots, M44 GRUB `2.14` GPG/stage/transplant verification, M44-06 interactive GUI installer QMP (5 scenarios / 16 PNGs), M44-04 3-VM ISO-detached boot E2E (5 PNGs, 5/5 M28 SHA-256 parity, `fsck.fat`/`e2fsck`), M44-08/09 RTL8139 network (incl. `18 × 500 B` UDP 8 KiB RX ring-wrap regression) & playback-only Intel ICH AC'97 audio WAV/DFT verification, and **`295/295`** total negative mutation self-tests (**`286/286`** automatic + `9/9` manual i386 dispatch).

## Quick Start (Ubuntu x86_64)

Install build and runtime dependencies:

    sudo apt-get install -y gcc-multilib gcc-mingw-w64-x86-64 nasm mtools \
      dosfstools e2fsprogs grub-pc-bin xorriso qemu-system-x86 python3 \
      python3-pil python3-yaml fonts-dejavu-core adwaita-icon-theme \
      zlib1g-dev curl gnupg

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

- `docs/M44_CAPABILITY_MATRIX.md` — Authoritative M44 (`v0.4.5` target) capability matrix (7-objective assessment + 14-area capability breakdown, implemented vs. tested vs. qualified vs. deferred)
- `docs/M44_RELEASE_CLOSEOUT_REPORT.md` — M44 release closeout report (FINALIZED — UNPUBLISHED — `3f562b1` RC Run #5 & CI Run #142 evidence, verbatim toolchain/checksums, all 14 M44-02 findings, `M44-T01`–`T12`, Task D GRUB anchors, RTL8139 RX ring fix, reproducibility breakdown, full GPL corresponding-source plan, Phase E checklist)
- `docs/RELEASE_NOTES_v0.4.5.md` — Finalized (unpublished) release notes for retargeted `v0.4.5` (`3f562b1` RC Run #5 digests & toolchain; awaiting separate Phase E owner decision)
- `docs/CREDITS.md` — Upstream attributions and deferred Qt/KDE acknowledgment (scoped as future/deferred; not a license-compliance substitute)
- `docs/STATUS.md` — Component maturity matrix separating implemented, tested, Phase A/B qualified, published (`v0.4.1`/`v0.4.0`), and deferred (`v0.5.0`) status
- `docs/ROADMAP.md` — Verified `M1`–`M30.1` history, `M31`–`M44` (`v0.4.5` target) status, and deferred `v0.5.0` gate
- `docs/CI_POLICY.md` — 3-tier CI architecture (`ci.yml`, `nightly.yml`, `release-candidate.yml`), test registry, Option 2/3 i386 criteria & `295/295` negative self-tests
- `docs/REUSE_POLICY.md` — 8-step ReactOS-first reuse policy (`9425bc517909906e8299c99653e2558c618a48bd`), license conflict matrix & 7-row contract template
- `docs/UPSTREAM_INVENTORY.md` — Reconciled M44 upstream inventory & provenance tracking (`third_party/UPSTREAM_MANIFEST.json`)
- `docs/INFRA_INVENTORY_M31.md` — M31.3 9-area NT driver/kernel infrastructure baseline audit
- `docs/QUALIFICATION_PROFILES.md` — M31.4 QEMU VM profiles, hardware/NIC/audio shortlist, and deferred Wine/Qt targets
- `docs/RELEASE_NOTES_v0.4.1.md` — Published `v0.4.1` (M30.1) GitHub pre-release notes (`8853b08`, Run #94, published `2026-12-06`)
- `docs/RELEASE_NOTES_v0.4.0.md` — Published `v0.4.0` (M30) GitHub pre-release notes (`ebf019b` published `2026-12-06`; flicker-fix candidate `26a8cb7`, Run #93)
- `docs/QUICKSTART.md` — Download, verify, boot, and run **APEX DOC STUDIO** in QEMU
- `docs/ARCHITECTURE.md` — High-level AMD64 kernel, PE32+ subsystem, storage, graphics, and boot modes
- `docs/DOCS_INDEX.md` — Full categorized index of all repository documentation (including historical `M31`–`M43` design and milestone reports)

## License

Original Apex OS code is licensed under the MIT License (source-informed components are documented transparently and are not labeled clean-room). Active unmodified copyleft components include ReactOS `null.c` (`GPL-2.0-or-later`) and GNU GRUB `2.14` (`GPL-3.0-or-later`). See `THIRD_PARTY_LICENSES.md` for pinned digests and license texts, `docs/CREDITS.md` for attributions, and `docs/REUSE_POLICY.md` for licensing prerequisites governing future deferred ReactOS, Wine (`LGPL-2.1-or-later`), and Qt (`LGPL-3.0-only`) integration.
