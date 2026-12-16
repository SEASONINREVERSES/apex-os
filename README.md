# Apex OS / Ape X

MIT-licensed **AMD64** NT-oriented OS in C/ASM (original Apex OS code; source-informed components follow repository provenance tracking and are not labeled clean-room) with PE32+ DLLs (`KERNEL32`/`MSVCRT`/`USER32`/`GDI32`), desktop-launched Ring 3 bitmap GUI apps & controls, interactive desktop polish (PS/2 key combos, right-click context menu, live CMOS RTC clock), blocking sync & stdio pipes, writable strict-8.3 **FAT32** (runtime/user partition) and writable **ext2** (sole supported bootable root partition), unmodified GNU GRUB `2.14` (`GPL-3.0-or-later`) independent boot staging, unmodified ReactOS `null.c` (`GPL-2.0-or-later`) proof port, unmodified upstream C utilities (`xxd`, `zlib` `minigzip`, `md4c` `md2html`), interactive graphical installer wizard, isolated-peer QEMU RTL8139 networking and playback-only Intel ICH AC'97 audio qualification, negative-path/lifecycle hardening, archival i386 preservation, multi-tier CI, and automated QMP/`fsck.fat`/`e2fsck` verification (`https://github.com/SEASONINREVERSES/apex-os`).

> **Current Status (`v0.4.5` published; M45 merged to `main`; M46 open/unmerged on PR #2; `v0.5.0` deferred):**
> - **Published release (`v0.4.5` — GitHub Latest pre-release):** Published `2026-12-14T08:21:33Z` at [Release `v0.4.5`](https://github.com/SEASONINREVERSES/apex-os/releases/tag/v0.4.5) (annotated tag `02783a7` → commit `60093b9`; shipped 13-asset bundle built from `3f562b1` / [RC Run #5](https://github.com/SEASONINREVERSES/apex-os/actions/runs/49166917593)). Published `v0.4.5` evidence supports **kernel ELF repeatability**, not byte-identical published media.
> - **Post-release M45 (merged to `main` at `104667f`):** Third-party audit remediation (WO 1–WO 9, candidate `38534d6`, merged `2026-12-15` via [PR #1](https://github.com/SEASONINREVERSES/apex-os/pull/1), tree-identical to `38534d6`). M45 candidate evidence covers **digest-pinned offline double-build media** (kernel ELF, ISO, disk template, `.tar.gz`, `.zip`), mandatory WO 6 zero-leak lifecycle/fault-containment/post-fault desktop checks, WO 5 ABI enforcement, and scoped WO 8 PE Qt gap analysis. Requires **GNU Make `4.3+`** for post-M45 AMD64 builds.
> - **Unreleased M46 (PR #2 open / unmerged on `m46-virtio-gpu-2d`):** PCI `virtio-gpu` 2D (`800x600x32`) scanout driver with clean BGA fallback and deterministic offline `APEX_BUILD_ID` ([PR #2](https://github.com/SEASONINREVERSES/apex-os/pull/2), head `f76d811`). Validated in [M46 Run `49866969791`](https://github.com/SEASONINREVERSES/apex-os/actions/runs/49866969791) (`f76d811`, `M46-T01`–`T07`) and [RC Run `49858132059`](https://github.com/SEASONINREVERSES/apex-os/actions/runs/49858132059) (`5ddd3d4`, offline WO 7 + M30 + BGA WO 6 + `M46-T08`). Independent post-fault `EXTM28.EXE` launch and clean exit on `virtio-gpu` is currently **unverified** (verified on BGA in RC WO 6).
> - **`v0.5.0` gate:** Genuine upstream Qt and genuine upstream Wine PE64 DLL compatibility remain **unqualified and deferred to `v0.5.0`** (M47–M50; M47 is next / not started; final Qt-gate decision remains with the project owner).

## Current Status & Versioning

- **Active filesystems:** **FAT32** (runtime/user partition, strict 8.3) and **ext2** (sole supported bootable root partition). Milestone 40 exFAT integration was **shelved indefinitely and removed** from the active tree on `2026-12-13` UTC (`2026-12-12` PST, commit `d17fef7`, CI guard `exfat=SHELVED_REMOVED`) per owner decision, in favor of integrating **ext3** at an undetermined future date.
- **Status boundary (`Published` vs. `Merged on main` vs. `Open PR / Unreleased` vs. `Deferred`):**
  - **Published GitHub pre-releases:**
    - **`v0.4.5`** (M44 AMD64 Developer Preview — **Latest**) — annotated tag `02783a7` → commit **`60093b9`**; shipped binaries built from **`3f562b1`** ([RC Run #5](https://github.com/SEASONINREVERSES/apex-os/actions/runs/49166917593), [CI Run #142](https://github.com/SEASONINREVERSES/apex-os/actions/runs/49166920501)), published **`2026-12-14T08:21:33Z`** ([Release `v0.4.5`](https://github.com/SEASONINREVERSES/apex-os/releases/tag/v0.4.5), 13 assets incl. GPL corresponding source). Kernel ELF repeatability verified; full published media is not claimed byte-identical.
    - **`v0.4.1`** (M30.1 Interactive Desktop Polish) — annotated tag `a271b4af` → commit **`8853b08`**, published **`2026-12-06T15:05:33Z`** ([CI Run #94](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47659446191), `docs/RELEASE_NOTES_v0.4.1.md`).
    - **`v0.4.0`** (M30 Release Polish) — annotated tag `f2110e7d` → commit **`ebf019b`**, published **`2026-12-06T13:01:38Z`** ([Run #92](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47649768873); flicker-fix candidate `26a8cb7`, [Run #93](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47656629110), `M30-T03` archive `SEASONINREVERSES/apex-os-i386` verified live).
    - **`i386-freeze-v0.2.38c`** (deprecated frozen standalone i386 baseline) — annotated tag `1f68fac8` → commit **`42b154e`** ([CI Run #69](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47526285424/job/145693444952), `17/17`, `2m 57s`).
  - **Post-release M45 (merged to `main`, `VERSION=0.4.5` held, no new tag published):**
    - Candidate **`38534d6`** merged to `main` at **`104667f`** ([PR #1](https://github.com/SEASONINREVERSES/apex-os/pull/1), `2026-12-15`, tree-identical). Passed all four M45 workflows: [RC Run `49544491695`](https://github.com/SEASONINREVERSES/apex-os/actions/runs/49544491695) (digest-pinned offline WO 7 double-build media + M30 + mandatory WO 6 BGA), [Chunk 2 Run `49541592315`](https://github.com/SEASONINREVERSES/apex-os/actions/runs/49541592315) (WO 3 GNU Make 4.3+ grouped targets + WO 4 Windows/Apex parity + WO 5 ABI enforcement), [CI Run `49544577309`](https://github.com/SEASONINREVERSES/apex-os/actions/runs/49544577309), and [WO 8 Run `49541592242`](https://github.com/SEASONINREVERSES/apex-os/actions/runs/49541592242) (Windows Qt 5.15.19 reference passed; Apex stopped at loader before entry; Option 2 closed M45 assessment).
  - **Unreleased M46 (open PR #2 on `m46-virtio-gpu-2d`, not merged or tagged):**
    - [PR #2](https://github.com/SEASONINREVERSES/apex-os/pull/2) (`f76d811`) adds PCI `virtio-gpu` 2D (`800x600x32`, no 3D/resize) + BGA fallback + deterministic offline `APEX_BUILD_ID` + M46–M48 design docs.
    - [M46 Run `49866969791`](https://github.com/SEASONINREVERSES/apex-os/actions/runs/49866969791) (`f76d811`, `m46-virtio-gpu.yml`) passed `M46-T01`–`T07`; [RC Run `49858132059`](https://github.com/SEASONINREVERSES/apex-os/actions/runs/49858132059) (`5ddd3d4`, `release-candidate.yml`) passed offline WO 7 double-build + M30 + BGA WO 6 + `M46-T08` (`build_id=git-5ddd3d4...`). Diff `5ddd3d4..f76d811` touches only `tools/m46_virtio_gpu/run_m46_qual.py` (consumed only by `m46-virtio-gpu.yml`). Independent post-fault `EXTM28.EXE` launch/exit on `virtio-gpu` is **unverified**.
  - **Deferred to `v0.5.0` / future releases:** Genuine upstream Qt (`WO8QT.EXE` + `qwindows.dll` and/or native `libqapex` QPA), genuine upstream Wine PE64 DLL binaries (`wine_dll_m38.c` and frozen `qt_widgets_m39.c` are internal Apex-native C11 prototypes, not upstream libraries), audio capture / full-duplex audio, hardware e1000 / on-wire DHCPv4 / DNS / Internet networking, `ext3`, 3D/dynamic-resize/physical-GPU display, and 32-bit PE32 user-mode apps on AMD64.

## Architecture & Four-Tier Support Matrix

**AMD64 (`x86_64`) is the sole actively developed kernel target** (`ARCH ?= amd64`). The standalone **i386 (`x86-32`) kernel is officially deprecated** in this repository.

| Tier | Scope | Details |
| :--- | :--- | :--- |
| **Supported & tested (`v0.4.5` published & M45 `main`)** | **AMD64 kernel, `331`-export PE32+ runtime, FAT32/ext2 & QEMU gates** | Desktop-launched **APEX DOC STUDIO** (`EXTM28.EXE`), double-buffered BGA compositor, PS/2 key combos/context menu/CMOS RTC Clock, unmodified upstream `XXD.EXE` / `MINIGZIP.EXE` / `MD2HTML.EXE`, unmodified GNU GRUB `2.14` independent boot (`FAT32` + `ext2`), interactive GUI installer (`M44-06` QMP), isolated-peer QEMU RTL8139 networking (`M44-08`), playback-only QEMU Intel ICH AC'97 audio (`M44-09`), M45 WO 5 ABI enforcement & WO 6 zero-leak lifecycle/post-fault desktop gate, `15` audited MinGW-w64 images (`649` imports), host 64-bit ASan+UBSan & `-m32` shared/PE32 checks. |
| **Deprecated & preserved separately** | **Standalone i386 (`x86-32`) kernel** | Preserved immutably at tag **`i386-freeze-v0.2.38c`** (commit `42b154e`, [CI Run #69](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47526285424/job/145693444952)) and live-verified in [`SEASONINREVERSES/apex-os-i386`](https://github.com/SEASONINREVERSES/apex-os-i386) (`M30-T03 PASS`). `make ARCH=i386` build-only smoke and `-m32` host/PE32 checks remain active on push/PR; `qemu-system-i386` checkout boots and frozen-ref verification are manual `workflow_dispatch` opt-ins only. Zero i386 source files deleted. |
| **Deferred (`v0.5.0` & future)** | **Upstream Wine/Qt, full-duplex audio, `ext3`, PE32-on-AMD64** | M47 PE64 loader/VMM/FAT32-LFN prerequisites (next / not started), M48 upstream Wine PE64 DLLs (with mandatory Stop/Go review), M49 upstream PE64 Qt (`WO8QT.EXE` + `qwindows.dll`), audio capture/full-duplex, e1000 / on-wire DHCPv4 / DNS / Internet networking, `ext3`, and 32-bit PE32 user-mode app execution on AMD64 (`docs/PE32_ON_AMD64_COMPATIBILITY_PLAN.md`). |
| **Shelved / Out of scope** | **Unsupported paths** | **exFAT** (shelved indefinitely and removed at `d17fef7`, `exfat=SHELVED_REMOVED`), 32-bit kernel-mode drivers (`.sys`), Linux-driver translation shims, hybrid-kernel experiments, bare-metal hardware / physical GPU guarantees, 3D/dynamic-resize display, and unverified arbitrary Windows application claims. |

## Capabilities

- **AMD64 Long Mode kernel (`base/`, `drivers/`, `windows/`, `lib/`, `net/`):** 4-level PML4 paging, strict W^X, `EFER.NXE`, **`2 MiB` kernel pool (`POOL64_SIZE` in `base/ntos/ke/amd64/hal64_bridge.c`)**, ELF physical end verified `< 0x00800000`, atomic `Mm64ProtectUserRegion`, rollback/PT reclamation, preemptive & blocking Ring 3 scheduler (`FXSAVE`/`FXRSTOR`, per-thread `TEB64` `IA32_GS_BASE`, `sti; hlt; cli` idle halt, FIFO wakeups, `Rip -= 2` pipe syscall restart, deadlock detection), `32`-slot sync objects (`Event`/`Mutex`/`Semaphore`), IRQL spinlocks, dual-CR3 child processes, `2,048 B` binary-clean anonymous `stdin`/`stdout`/`stderr` pipes, `APEX_TRY` + `ProbeForRead`/`ProbeForWrite` user-pointer guards (`ERROR_NOACCESS=998`), isolated Ring 3 fault termination (`0xC0000005`) with verified zero-leak resource reclamation and same-boot post-fault desktop recovery (WO 6), full-volume strict-8.3 writable **FAT32** (depth `<= 8`, dual `FAT1`/`FAT2` + rollback, FSInfo sync, CWD, `8` find handles), writable **ext2** (sole supported bootable root partition), M32 NT-oriented driver foundation + unmodified ReactOS `null.c` proof port, M33 software GDI/USER (`gdi_surf.c`, `user_wm.c`), M41/M42 `ext2`-only installation engine & 6-page graphical installer wizard with official `Ape X` logo (`0x9C3D7EE6`), QEMU RTL8139 (`0x10EC:0x8139`) isolated-peer networking (with `WRAP=0` `RCR=0x0000000F` modulo-8192 RX ring handling), QEMU Intel ICH AC'97 (`0x8086:0x2415`) playback-only audio (48 kHz stereo `S16_LE`), PS/2 keyboard (`IRQ1`, modifiers/chords/`F1`–`F12`/`0xE0` nav) + mouse (`IRQ12`) with IRQ locking, double-buffered desktop compositor with right-click context menu & live MC146818 CMOS RTC Clock (`apps/clock_app.c`), Shadow SSDT64 bitmap/clipping GDI pools (`32` DCs, `16` 32-bpp DIBs, `16` `HRGN`s, `BitBlt`), and interactive desktop external launcher with leak accounting. *(Unreleased on PR #2: PCI `virtio-gpu` 2D `800x600x32` scanout with clean BGA fallback.)*
- **PE32+ compatibility DLLs (`331` unique exports; ABI enforced separately by M45 WO 5):** `KERNEL32.DLL` (`108`), `MSVCRT.DLL` (`159`; `2 MiB` heap arena), `USER32.DLL` (`42`; pure Ring 3 `WS_CHILD` tree and built-in `BUTTON`/`EDIT`/`LISTBOX`/`STATIC` controls, zero `KeUserModeCallback`, no cross-import on `GDI32.DLL`), `GDI32.DLL` (`22`; strictly stateless 2-section `.text` + `.edata` PE). Internal Apex-native C11 prototypes `lib/apex_compat/wine_dll_m38.c` and frozen `lib/apex_compat/qt_widgets_m39.c` are **not** upstream Wine DLL binaries or upstream Qt libraries.
- **Pinned unmodified upstream components (`6` active entries in `third_party/UPSTREAM_MANIFEST.json` + `1` imported candidate):**
  - `XXD.EXE` — `vim/vim` `v9.1.1616` (`src/xxd/xxd.c`, Vim License)
  - `MINIGZIP.EXE` — `madler/zlib` `v1.3.2` (`test/minigzip.c` + 15 root `.c`, zlib License)
  - `MD2HTML.EXE` — `mity/md4c` `v0.6.0` (CommonMark 0.31.2 + GFM, MIT License)
  - **GNU GRUB `2.14`** — unmodified `grub-2.14.tar.xz` (`GPL-3.0-or-later`, SHA-256 + OpenPGP primary-key verified) for independent `i386-pc` FAT32/ext2 installed boot
  - **DejaVu Fonts** & **Adwaita Icon Theme** (pinned distribution assets)
  - **ReactOS `null.c`** — unmodified proof-port candidate (`GPL-2.0-or-later`, ReactOS pin `9425bc517909906e8299c99653e2558c618a48bd`)
- **Automated CI Verification:** Fast Gate (`ci.yml`), Nightly (`nightly.yml`, kernel-only `M31-T04` double-build), Release Candidate (`release-candidate.yml`, digest-pinned offline WO 7 double-build media + M30 + mandatory WO 6 BGA gate), M45 Chunk 2 (`m45-chunk2.yml`, WO 3/4/5) & WO 8 (`m45-wo8-qt-qual.yml`), and the dedicated unreleased M46 workflow (`m46-virtio-gpu.yml` on PR #2). See `docs/CI_POLICY.md`.

## Quick Start (Building from Source on Ubuntu x86_64)

> **Build prerequisite (post-M45):** Post-M45 AMD64 builds require **GNU Make `4.3+`** for grouped multi-output targets (`&:`) in `Makefile` (Ubuntu 22.04+ or Termux `pkg upgrade make`). To run the published `v0.4.5` VM bundle without building from source, see [`docs/QUICKSTART.md`](docs/QUICKSTART.md).

Install build and runtime dependencies:

    sudo apt-get install -y make gcc-multilib gcc-mingw-w64-x86-64 nasm mtools \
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

- [`docs/QUICKSTART.md`](docs/QUICKSTART.md) — Download, verify, boot, and run the published **`v0.4.5`** VM bundle (**APEX DOC STUDIO**), plus ISO-preview vs. VM-disk installation scope
- [`docs/TROUBLESHOOTING.md`](docs/TROUBLESHOOTING.md) — QEMU setup fixes, backup/disk-identification before reset, serial logs, and known `v0.4.5` limitations
- [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md) — High-level AMD64 kernel (`2 MiB` pool), PE32+ subsystem, FAT32/ext2 storage, BGA display (+ unreleased M46 `virtio-gpu` 2D), and boot modes
- [`docs/STATUS.md`](docs/STATUS.md) — Component maturity matrix separating published `v0.4.5`, merged M45 (`104667f`), unreleased M46 (PR #2), and deferred `v0.5.0`
- [`docs/ROADMAP.md`](docs/ROADMAP.md) — Verified `M1`–`M45` history, authorized `M46`–`M50` (`v0.5.0`) plan, M48 Stop/Go gate, and owner Qt-gate boundary
- [`docs/CI_POLICY.md`](docs/CI_POLICY.md) — Multi-tier CI architecture (`ci.yml`, `nightly.yml`, `release-candidate.yml`, M45 workflows, unreleased `m46-virtio-gpu.yml`), WO 5 ABI enforcement, i386 Option 2 opt-ins, and M46 evidence matrix
- [`docs/QUALIFICATION_PROFILES.md`](docs/QUALIFICATION_PROFILES.md) — Host/container toolchains, published `v0.4.5` QEMU profiles (ISO-detached `ext2`, isolated-peer RTL8139, playback-only AC'97), and unreleased M46 display profiles
- [`docs/RELEASE_PROCESS.md`](docs/RELEASE_PROCESS.md) — Current RC qualification, immutable-bundle, M30+WO 6, hash-parity, and publication policy (with `v0.4.0` script marked historical)
- [`docs/WO6_LIFECYCLE_CONTRACT.md`](docs/WO6_LIFECYCLE_CONTRACT.md) — AMD64 Ring 3 lifecycle, fault-containment, `\QUAL\` staging, and same-boot post-fault desktop contract
- [`docs/WO8_PE_QT_QUALIFICATION_CONTRACT.md`](docs/WO8_PE_QT_QUALIFICATION_CONTRACT.md) — Windows x64 PE Qt qualification contract, 4-stage attribution taxonomy, and scoped M45 WO 8 results
- [`docs/DOCS_INDEX.md`](docs/DOCS_INDEX.md) — Categorized index separating current guides, publication records, qualification contracts, and historical `M1`–`M44` snapshots

## License

Original Apex OS code is licensed under the MIT License (source-informed components are documented transparently and are not labeled clean-room). Active unmodified copyleft components include ReactOS `null.c` (`GPL-2.0-or-later`) and GNU GRUB `2.14` (`GPL-3.0-or-later`). See `THIRD_PARTY_LICENSES.md` for pinned digests and license texts, `docs/CREDITS.md` for attributions, and `docs/REUSE_POLICY.md` for licensing prerequisites governing future deferred ReactOS, Wine (`LGPL-2.1-or-later`), and Qt (`LGPL-3.0-only`) integration.
