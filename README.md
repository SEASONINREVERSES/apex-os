# Apex OS / Ape X

**Apex OS (Ape X)** is an MIT-licensed **AMD64** NT-oriented operating system written in C and Assembly (`https://github.com/SEASONINREVERSES/apex-os`). It boots in QEMU with a custom AMD64 Long Mode kernel, a `331`-export PE32+ Win32/CRT runtime (`KERNEL32`, `MSVCRT`, `USER32`, `GDI32`), a double-buffered bitmap GUI desktop, writable FAT32 and `ext2` storage, an interactive graphical installer using unmodified GNU GRUB `2.14`, and unmodified upstream C utilities (`xxd`, `minigzip`, `md2html`).

Original Apex OS code is MIT-licensed; source-informed components follow repository provenance tracking and are not labeled clean-room. Active copyleft components are limited to unmodified GNU GRUB `2.14` (`GPL-3.0-or-later`) and unmodified ReactOS `null.c` (`GPL-2.0-or-later`).

## Current Release Status

- **Published Latest (`v0.4.5` pre-release):** Published `2026-12-14T08:21:33Z` at [Release `v0.4.5`](https://github.com/SEASONINREVERSES/apex-os/releases/tag/v0.4.5) (13 assets incl. GPL corresponding source; annotated tag `02783a7` → commit `60093b9`; shipped binaries built from `3f562b1` / [RC Run #5](https://github.com/SEASONINREVERSES/apex-os/actions/runs/49166917593)). Published `v0.4.5` evidence verifies **kernel ELF repeatability**, not byte-identical published media.
- **Merged on `main` (post-release M45, `104667f`):** Third-party audit remediation (WO 1–WO 9, candidate `38534d6`, merged `2026-12-15` via [PR #1](https://github.com/SEASONINREVERSES/apex-os/pull/1), `VERSION=0.4.5` held, no new tag published). Adds digest-pinned offline WO 7 double-build media, WO 5 ABI enforcement, mandatory WO 6 zero-leak lifecycle/post-fault BGA desktop gating, and scoped WO 8 PE Qt gap analysis. Requires **GNU Make `4.3+`**.
- **Unreleased M46 (open PR #2, not merged or tagged):** [PR #2](https://github.com/SEASONINREVERSES/apex-os/pull/2) (`m46-virtio-gpu-2d` @ `f76d811`) adds PCI `virtio-gpu` 2D (`800x600x32`, no 3D/resize) with clean BGA fallback and deterministic offline `APEX_BUILD_ID`. Verified in [M46 Run `49866969791`](https://github.com/SEASONINREVERSES/apex-os/actions/runs/49866969791) (`f76d811`, `M46-T01`–`T07`) and [RC Run `49858132059`](https://github.com/SEASONINREVERSES/apex-os/actions/runs/49858132059) (`5ddd3d4`, offline WO 7 + M30 + BGA WO 6 + `M46-T08`; diff `5ddd3d4..f76d811` touches only `tools/m46_virtio_gpu/run_m46_qual.py`). Independent post-fault `EXTM28.EXE` launch/exit on `virtio-gpu` is currently **unverified** (verified on BGA).
- **Deferred (`v0.5.0` / M47–M50):** Genuine upstream Wine PE64 DLLs and genuine upstream Qt remain **unqualified and deferred to `v0.5.0`** (M47 is next / not started; final Qt-gate authority rests with the project owner).
- **Earlier published baselines & historical M44 audit records:** `v0.4.1` (`8853b08`), `v0.4.0` (`ebf019b`), and frozen i386 `i386-freeze-v0.2.38c` (`42b154e`, mirrored in [`SEASONINREVERSES/apex-os-i386`](https://github.com/SEASONINREVERSES/apex-os-i386)). Historical M44 Phase A/B/D pre-publication chronology and closeout logs are preserved in [`docs/M44_RELEASE_CLOSEOUT_REPORT.md`](docs/M44_RELEASE_CLOSEOUT_REPORT.md) and [`CHANGELOG.md`](CHANGELOG.md).

## Tested Capabilities & Support Boundaries

### What Works Today (QEMU AMD64)
- **AMD64 Long Mode kernel:** 4-level PML4 paging with W^X and `EFER.NXE`, `2 MiB` global kernel pool (`POOL64_SIZE`), preemptive/blocking Ring 3 scheduler (`FXSAVE`/`FXRSTOR`, `TEB64`), `32` sync objects, dual-CR3 child processes, `2,048 B` anonymous stdio pipes, `APEX_TRY` user-pointer probing, and isolated Ring 3 fault termination (`0xC0000005`) with zero-leak reclamation and same-boot post-fault desktop recovery (WO 6).
- **PE32+ runtime (`331` unique exports; ABI enforced by WO 5):** `KERNEL32.DLL` (`108`), `MSVCRT.DLL` (`159`, per-process `2 MiB` arena), `USER32.DLL` (`42`, pure Ring 3 controls, zero `KeUserModeCallback`), and `GDI32.DLL` (`22`, stateless PE; Shadow SSDT64 pools: `32` DCs, `16` DIBs, `16` `HRGN`s).
- **Desktop GUI & unmodified upstream apps:** Double-buffered BGA compositor, PS/2 keyboard/mouse, right-click context menu, live CMOS RTC Clock, desktop-launched **APEX DOC STUDIO** (`EXTM28.EXE`), and pinned unmodified `XXD.EXE` (`vim` `v9.1.1616`), `MINIGZIP.EXE` (`zlib` `v1.3.2`), and `MD2HTML.EXE` (`md4c` `v0.6.0`).
- **Storage & independent boot:** Writable strict-8.3 **FAT32** (depth `<= 8`, `8` find handles) for runtime/user files and PE loading; writable `e2fsck`-verified **ext2** as the sole supported bootable root partition (guest PE loader reads FAT32 only); 6-page graphical installer wizard and unmodified GNU GRUB `2.14` ISO-detached boot.
- **Qualified QEMU hardware scope:** **Isolated-peer UDP** RTL8139 networking (`0x10EC:0x8139`, `WRAP=0` 8 KiB RX ring; no Ring 3 Winsock TCP/DNS/DHCP, e1000, or live Internet) and **playback-only** Intel ICH AC'97 audio (`0x8086:0x2415`, 48 kHz stereo `S16_LE`; no capture/full-duplex).

### Support Matrix

| Tier | Scope | Boundary |
| :--- | :--- | :--- |
| **Supported & tested** | AMD64 kernel (`v0.4.5` & M45 `main`) | QEMU VM preview only; BGA desktop, `331`-export PE32+ runtime, FAT32/ext2, GRUB `2.14` installer, isolated-peer UDP RTL8139, playback-only AC'97, WO 5/6/7 gates. |
| **Deprecated** | Standalone i386 (`x86-32`) kernel | Frozen at `i386-freeze-v0.2.38c` (`42b154e`) and [`SEASONINREVERSES/apex-os-i386`](https://github.com/SEASONINREVERSES/apex-os-i386); build-only smoke in CI, manual `workflow_dispatch` QEMU opt-in. |
| **Deferred (`v0.5.0`+)** | Upstream Wine/Qt, `ext3`, PE32-on-AMD64 | M47 loader/VMM/storage prerequisites (next), M48 upstream Wine (Stop/Go gate), M49 upstream Qt, full-duplex audio, TCP/DNS/DHCP/Internet, `ext3`, 32-bit PE32 apps on AMD64. Internal C11 prototypes (`wine_dll_m38.c`, `qt_widgets_m39.c`) are **not** upstream libraries. |
| **Shelved / Out of scope** | Unsupported paths | **exFAT** (shelved/removed at `d17fef7`), 32-bit `.sys` drivers, Linux driver shims, bare-metal hardware/physical GPU guarantees, 3D/dynamic-resize display, arbitrary Windows app claims. |

## Quick Start

### 1. Run the Published `v0.4.5` VM Bundle (Fastest)
Download the pre-built QEMU VM bundle from [Release `v0.4.5`](https://github.com/SEASONINREVERSES/apex-os/releases/tag/v0.4.5) and follow [`docs/QUICKSTART.md`](docs/QUICKSTART.md) for checksum verification, launch scripts (`launch-apex-os.sh` / `launch-apex-os.bat`), and ISO-preview vs. VM-disk installation instructions.

### 2. Build & Boot from Source (Ubuntu x86_64)
Post-M45 AMD64 builds require **GNU Make `4.3+`** (Ubuntu 22.04+ or Termux `pkg upgrade make`).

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
- [`docs/TROUBLESHOOTING.md`](docs/TROUBLESHOOTING.md) — QEMU setup fixes, disk backup/identification before reset, serial logs, and known `v0.4.5` limitations
- [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md) — AMD64 kernel (`2 MiB` pool), PE32+ subsystem, FAT32/ext2 storage, BGA display (+ unreleased M46 `virtio-gpu` 2D), and boot modes
- [`docs/STATUS.md`](docs/STATUS.md) — Component maturity matrix separating published `v0.4.5`, merged M45 (`104667f`), unreleased M46 (PR #2), and deferred `v0.5.0`
- [`docs/ROADMAP.md`](docs/ROADMAP.md) — Verified `M1`–`M45` history, authorized `M46`–`M50` (`v0.5.0`) plan, M48 Stop/Go gate, and owner Qt-gate boundary
- [`docs/CI_POLICY.md`](docs/CI_POLICY.md) — Multi-tier CI architecture, WO 5 ABI enforcement, i386 opt-ins, and M46 evidence matrix
- [`docs/QUALIFICATION_PROFILES.md`](docs/QUALIFICATION_PROFILES.md) — Toolchains, published `v0.4.5` QEMU profiles (ISO-detached `ext2`, isolated-peer UDP RTL8139, playback-only AC'97), and unreleased M46 display profiles
- [`docs/RELEASE_PROCESS.md`](docs/RELEASE_PROCESS.md) — RC qualification, immutable-bundle, M30+WO 6, hash-parity, and publication policy
- [`docs/WO6_LIFECYCLE_CONTRACT.md`](docs/WO6_LIFECYCLE_CONTRACT.md) — Ring 3 lifecycle, fault-containment, `\QUAL\` staging, and same-boot post-fault desktop contract
- [`docs/WO8_PE_QT_QUALIFICATION_CONTRACT.md`](docs/WO8_PE_QT_QUALIFICATION_CONTRACT.md) — Windows x64 PE Qt qualification contract, 4-stage attribution taxonomy, and scoped M45 WO 8 results
- [`docs/DOCS_INDEX.md`](docs/DOCS_INDEX.md) — Full index separating current guides, publication records, qualification contracts, and historical `M1`–`M44` snapshots

## License

Original Apex OS code is licensed under the MIT License. Active unmodified copyleft components are ReactOS `null.c` (`GPL-2.0-or-later`) and GNU GRUB `2.14` (`GPL-3.0-or-later`). See [`THIRD_PARTY_LICENSES.md`](THIRD_PARTY_LICENSES.md), [`docs/CREDITS.md`](docs/CREDITS.md), and [`docs/REUSE_POLICY.md`](docs/REUSE_POLICY.md) for digests, attributions, and future Wine (`LGPL-2.1-or-later`) / Qt (`LGPL-3.0-only`) licensing rules.
