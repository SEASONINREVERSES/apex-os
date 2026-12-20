# Apex OS / Ape X

**Apex OS (Ape X)** is an MIT-licensed **AMD64** NT-oriented operating system written in C and Assembly (`https://github.com/SEASONINREVERSES/apex-os`). It boots in QEMU with a custom AMD64 Long Mode kernel, a PE32+ Win32/CRT runtime (`KERNEL32`, `MSVCRT`, `USER32`, `GDI32` — `671` exports on `main` with all `331` `v0.4.5` ordinals locked), dual-backend BGA + PCI `virtio-gpu` 2D bitmap desktop, writable FAT32 (with read-only VFAT LFN) and `ext2` storage, an interactive graphical installer using unmodified GNU GRUB `2.14`, unmodified upstream C utilities (`xxd`, `minigzip`, `md2html`), reproducibly built upstream Wine `10.0` PE64 DLLs (`SHLWAPI.DLL`, `VERSION.DLL`), and live-qualified upstream ICU-free Qt `5.15.2` (`WO8QT.EXE` + `platforms/qwindows.dll`).

Original Apex OS code is MIT-licensed; source-informed components follow repository provenance tracking and are not labeled clean-room. Active copyleft components are unmodified GNU GRUB `2.14` (`GPL-3.0-or-later`), unmodified ReactOS `null.c` (`GPL-2.0-or-later`), and unmodified upstream Wine `10.0` Ring 3 PE64 DLL sources (`LGPL-2.1-or-later`). Upstream Qt `5.15.2` (`LGPL-3.0-only`) is used strictly in CI qualification and is not shipped in the base release bundle.

## Current Release Status

- **Published Latest (`v0.4.5` pre-release):** Published `2026-12-14T08:21:33Z` at [Release `v0.4.5`](https://github.com/SEASONINREVERSES/apex-os/releases/tag/v0.4.5) (13 assets incl. GPL corresponding source; annotated tag `02783a7` → commit `60093b9`; shipped binaries built from `3f562b1` / [RC Run #5](https://github.com/SEASONINREVERSES/apex-os/actions/runs/49166917593)). Published `v0.4.5` evidence verifies **kernel ELF repeatability**, not byte-identical published media.
- **Merged on `main` (`eef1ce4`, `VERSION=0.4.5` held, untagged — M45–M49 complete):**
  - **M45 (`104667f`, [PR #1](https://github.com/SEASONINREVERSES/apex-os/pull/1)):** GNU Make `4.3+` grouped targets & depfiles, WO 4 Windows/Apex parity, WO 5 ABI enforcement, WO 6 zero-leak lifecycle/post-fault BGA desktop gating, and WO 7 digest-pinned offline double-build media.
  - **M46 (`b7cbc9b`, [PR #2](https://github.com/SEASONINREVERSES/apex-os/pull/2)):** PCI `virtio-gpu` 2D (`800x600x32`, 2D-only) with automatic BGA fallback, deterministic offline `APEX_BUILD_ID`, and same-boot post-fault `EXTM28.EXE` parity on pure `virtio-gpu-pci`.
  - **M47 (`1ac2157`, [PR #4](https://github.com/SEASONINREVERSES/apex-os/pull/4)):** Read-only VFAT LFN, `O(1)`-pool streaming page-backed PE64 loader (`>= 34 MiB`), wide rebase arena (`2.5 GiB`), topological `DllMain`, PE32+ static TLS dir 9, and guest-usable x64 `.pdata`/`UNWIND_INFO` unwinding.
  - **M48 (`988c4b9`, [PR #5](https://github.com/SEASONINREVERSES/apex-os/pull/5)):** Reproducibly built offline upstream Wine `10.0` (`2e9cb99369e5`, `LGPL-2.1-or-later`) `SHLWAPI.DLL` and `VERSION.DLL` with corresponding-source bundle, WO 6 zero-leak teardown, and native Windows NT parity.
  - **M49 (`eef1ce4`, [PR #6](https://github.com/SEASONINREVERSES/apex-os/pull/6)):** Live upstream ICU-free Qt `5.15.2` (`WO8QT.EXE` + `platforms/qwindows.dll`) passing all 5 WO 8 criteria on **both** BGA `800x600x32` and pure `virtio-gpu` 2D with same-boot `gui-release` desktop recovery, `0` leaks, `671` core DLL exports (all `331` `v0.4.5` ordinals intact), and `15` reproducible MIT Tier 2 DLLs.
- **In Progress (`M50` / `v0.5.0` Promotion Readiness, [Draft PR #7](https://github.com/SEASONINREVERSES/apex-os/pull/7)):** Unified exact-bundle RC qualification (`release-candidate.yml` wiring M46–M49 onto the immutable WO 7 bundle), Nightly `M31-T04` fix, docs/licensing refresh, and pre-promotion `v0.5.0` checklist. `VERSION` remains `0.4.5` pending explicit owner bump/tag approval.
- **Earlier published baselines & historical M44 audit records:** `v0.4.1` (`8853b08`), `v0.4.0` (`ebf019b`), and frozen i386 `i386-freeze-v0.2.38c` (`42b154e`, mirrored in [`SEASONINREVERSES/apex-os-i386`](https://github.com/SEASONINREVERSES/apex-os-i386)). Historical M44 Phase A/B/D pre-publication chronology and closeout logs are preserved in [`docs/M44_RELEASE_CLOSEOUT_REPORT.md`](docs/M44_RELEASE_CLOSEOUT_REPORT.md) and [`CHANGELOG.md`](CHANGELOG.md).

## Tested Capabilities & Support Boundaries

### What Works Today (QEMU AMD64)
- **AMD64 Long Mode kernel:** 4-level PML4 paging with strict W^X and `EFER.NXE`, `2 MiB` global kernel pool (`POOL64_SIZE`), `O(1)`-pool page-backed streaming PE64 loader (`>= 34 MiB`), `256 KiB` Ring 3 stacks, `64`-module loader table, preemptive/blocking scheduler (`FXSAVE`/`FXRSTOR`, `TEB64`), `32` sync objects, dual-CR3 child processes, `2,048 B` anonymous stdio pipes, `APEX_TRY` probing, and isolated Ring 3 fault termination (`0xC0000005`) with zero-leak reclamation and same-boot post-fault desktop recovery (WO 6).
- **PE32+ runtime (`671` core exports on `main`; `331` locked `v0.4.5` ordinals preserved by WO 5):** `KERNEL32.DLL` (`224`), `MSVCRT.DLL` (`238`, per-process `2 MiB` arena), `USER32.DLL` (`156`, pure Ring 3 controls, zero `KeUserModeCallback`, zero `GDI32.DLL` imports), and `GDI32.DLL` (`53`, stateless 2-section `.text` + `.edata` PE), plus reproducible upstream Wine `10.0` `SHLWAPI.DLL` & `VERSION.DLL` and `15` reproducible MIT Tier 2 DLLs (`102` exports).
- **Desktop GUI, upstream apps & Qt 5.15.2:** Double-buffered BGA `800x600x32` and PCI `virtio-gpu` 2D compositors, PS/2 keyboard/mouse, right-click context menu, live CMOS RTC Clock, desktop-launched **APEX DOC STUDIO** (`EXTM28.EXE`), pinned unmodified `XXD.EXE` (`vim` `v9.1.1616`), `MINIGZIP.EXE` (`zlib` `v1.3.2`), `MD2HTML.EXE` (`md4c` `v0.6.0`), and live-qualified ICU-free upstream Qt `5.15.2` (`WO8QT.EXE` + `platforms/qwindows.dll`).
- **Storage & independent boot:** Writable strict-8.3 **FAT32** with read-only VFAT LFN resolution and `O(1)`-pool streaming file reads for runtime/user files and PE loading; writable `e2fsck`-verified **ext2** as the sole supported bootable root partition (guest PE loader reads FAT32 only); 6-page graphical installer wizard and unmodified GNU GRUB `2.14` ISO-detached boot.
- **Qualified QEMU hardware scope:** **Isolated-peer UDP** RTL8139 networking (`0x10EC:0x8139`, `WRAP=0` 8 KiB RX ring; no Ring 3 Winsock TCP/DNS/DHCP, e1000, or live Internet) and **playback-only** Intel ICH AC'97 audio (`0x8086:0x2415`, 48 kHz stereo `S16_LE`; no capture/full-duplex).

### Support Matrix

| Tier | Scope | Boundary |
| :--- | :--- | :--- |
| **Supported & tested** | AMD64 kernel (`v0.4.5` & M45–M49 `main`) | QEMU VM preview only; BGA + `virtio-gpu` 2D desktop, `671`-export PE32+ runtime (`331` locked `v0.4.5`), FAT32 (read-only LFN) / `ext2`, GRUB `2.14` installer, isolated-peer UDP RTL8139, playback-only AC'97, Wine `10.0` `SHLWAPI`/`VERSION`, ICU-free Qt `5.15.2` qualification, WO 5/6/7/8 gates. |
| **Deprecated** | Standalone i386 (`x86-32`) kernel | Frozen at `i386-freeze-v0.2.38c` (`42b154e`) and [`SEASONINREVERSES/apex-os-i386`](https://github.com/SEASONINREVERSES/apex-os-i386); build-only smoke in CI, manual `workflow_dispatch` QEMU opt-in. |
| **Deferred / Unqualified** | Post-`v0.5.0` tracks | Termux GNU Make `4.3+` on-device build (**`unqualified`** until verified on device), native `libqapex` QPA, full-duplex audio, TCP/DNS/DHCP/Internet, `ext3`, 32-bit PE32 apps on AMD64. Internal C11 prototypes (`wine_dll_m38.c`, `qt_widgets_m39.c`) are **not** upstream libraries. |
| **Shelved / Out of scope** | Unsupported paths | **exFAT** (shelved/removed at `d17fef7`), 32-bit `.sys` drivers, Linux driver shims, bare-metal hardware/physical GPU guarantees, 3D/dynamic-resize display, arbitrary Windows app claims. |

## Quick Start

### 1. Run the Published `v0.4.5` VM Bundle (Fastest)
Download the pre-built QEMU VM bundle from [Release `v0.4.5`](https://github.com/SEASONINREVERSES/apex-os/releases/tag/v0.4.5) and follow [`docs/QUICKSTART.md`](docs/QUICKSTART.md) for checksum verification, launch scripts (`launch-apex-os.sh` / `launch-apex-os.bat`), and ISO-preview vs. VM-disk installation instructions.

### 2. Build & Boot from Source (Ubuntu x86_64)
Post-M45 AMD64 builds require **GNU Make `4.3+`** (Ubuntu 22.04+; Termux on-device build is currently **`unqualified`** until verified on hardware).

Install dependencies:

    sudo apt-get install -y make gcc-multilib gcc-mingw-w64-x86-64 nasm mtools \
      dosfstools e2fsprogs grub-pc-bin xorriso qemu-system-x86 python3 \
      python3-pil python3-yaml fonts-dejavu-core adwaita-icon-theme \
      zlib1g-dev curl gnupg

Fetch pinned unmodified upstream utilities (`XXD.EXE`, `MINIGZIP.EXE`, `MD2HTML.EXE`) and verify reuse controls:

    bash tools/fetch_m16_xxd.sh
    bash tools/fetch_m27_utils.sh
    python3 -B tools/verify_m31_reuse_controls.py --self-test
    python3 -B tools/verify_m31_reuse_controls.py --repo-root .

Build AMD64 (default), run host checks, and boot in QEMU:

    make host-check
    make all
    bash tools/build_and_boot_amd64.sh      # headless serial
    bash tools/build_and_boot_amd64_gui.sh  # graphical BGA desktop

Verify or export the deprecated frozen i386 baseline (`i386-freeze-v0.2.38c`):

    bash tools/verify_i386_freeze.sh i386-freeze-v0.2.38c
    bash tools/export_i386_preservation_repo.sh --dry-run

## Key Documentation

- [`docs/QUICKSTART.md`](docs/QUICKSTART.md) — Download, verify, boot, and run the published `v0.4.5` VM bundle (**APEX DOC STUDIO**), plus ISO-preview vs. VM-disk installation scope
- [`docs/TROUBLESHOOTING.md`](docs/TROUBLESHOOTING.md) — QEMU setup fixes, disk backup/identification before reset, serial logs, and known limitations
- [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md) — AMD64 kernel (`2 MiB` pool), PE32+ subsystem, FAT32/ext2 storage, BGA + `virtio-gpu` 2D display, and boot modes
- [`docs/STATUS.md`](docs/STATUS.md) — Component maturity matrix separating published `v0.4.5`, merged M45–M49 (`eef1ce4`), and M50 pre-promotion readiness
- [`docs/ROADMAP.md`](docs/ROADMAP.md) — Verified `M1`–`M49` history, `M50` (`v0.5.0`) promotion gate, and post-`v0.5.0` tracks
- [`docs/M50_PROMOTION_CHECKLIST.md`](docs/M50_PROMOTION_CHECKLIST.md) — M50 / `v0.5.0` pre-promotion gate checklist, licensing audit, and owner sign-off steps
- [`docs/RELEASE_NOTES_v0.5.0.md`](docs/RELEASE_NOTES_v0.5.0.md) — Pre-promotion draft release notes for `v0.5.0` (`VERSION=0.4.5` held)
- [`docs/CI_POLICY.md`](docs/CI_POLICY.md) — Multi-tier CI architecture, WO 5 ABI enforcement, i386 opt-ins, and qualification matrix
- [`docs/QUALIFICATION_PROFILES.md`](docs/QUALIFICATION_PROFILES.md) — Toolchains, QEMU profiles, and M46–M49 qualification harnesses
- [`docs/RELEASE_PROCESS.md`](docs/RELEASE_PROCESS.md) — RC qualification, immutable-bundle, M30+WO 6, hash-parity, and publication policy
- [`docs/WO6_LIFECYCLE_CONTRACT.md`](docs/WO6_LIFECYCLE_CONTRACT.md) — Ring 3 lifecycle, fault-containment, `\QUAL\` staging, and same-boot post-fault desktop contract
- [`docs/WO8_PE_QT_QUALIFICATION_CONTRACT.md`](docs/WO8_PE_QT_QUALIFICATION_CONTRACT.md) — Windows x64 PE Qt qualification contract and 4-stage attribution taxonomy
- [`docs/DOCS_INDEX.md`](docs/DOCS_INDEX.md) — Full index separating current guides, publication records, design specs, and historical `M1`–`M44` snapshots

## License

Original Apex OS code is licensed under the MIT License. Active unmodified copyleft components are ReactOS `null.c` (`GPL-2.0-or-later`), GNU GRUB `2.14` (`GPL-3.0-or-later`), and upstream Wine `10.0` selective PE64 DLL sources (`LGPL-2.1-or-later`). Upstream Qt `5.15.2` (`LGPL-3.0-only`) is qualification-only and not shipped in the base release bundle. See [`THIRD_PARTY_LICENSES.md`](THIRD_PARTY_LICENSES.md), [`docs/CREDITS.md`](docs/CREDITS.md), and [`docs/REUSE_POLICY.md`](docs/REUSE_POLICY.md).
