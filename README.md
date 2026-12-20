# Apex OS / Ape X

**Apex OS (Ape X)** is an MIT-licensed **AMD64** NT-oriented operating system written in C and Assembly ([`SEASONINREVERSES/apex-os`](https://github.com/SEASONINREVERSES/apex-os)). At **`v0.5.0`**, it boots in QEMU with a custom AMD64 Long Mode kernel, a `671`-export PE32+ Win32/CRT runtime, a dual-backend BGA + PCI `virtio-gpu` 2D bitmap desktop, writable FAT32 (with read-only VFAT LFN) and `ext2` storage, an interactive graphical installer using unmodified GNU GRUB `2.14`, unmodified upstream C utilities, reproducibly built upstream Wine `10.0` PE64 DLLs, and live-qualified upstream ICU-free Qt `5.15.2` execution.

Original Apex OS code is MIT-licensed; source-informed components follow repository provenance tracking and are not labeled clean-room. Active copyleft components are unmodified GNU GRUB `2.14` (`GPL-3.0-or-later`), unmodified ReactOS `null.c` (`GPL-2.0-or-later`), and unmodified upstream Wine `10.0` Ring 3 PE64 DLL sources (`LGPL-2.1-or-later`). Upstream Qt `5.15.2` (`LGPL-3.0-only`) is used strictly in CI qualification and is not shipped in the base release bundle.

## Architecture & Verified Capabilities (`v0.5.0`)

- **AMD64 Long Mode Kernel:** 4-level PML4 paging with strict W^X and `EFER.NXE`, `2 MiB` global kernel pool (`POOL64_SIZE`), `O(1)`-pool page-backed streaming PE64 loader (`>= 34 MiB`), `2.5 GiB` rebase arena, `256 KiB` Ring 3 stacks, `64`-module loader table, topological `DllMain`, PE32+ static TLS dir 9, guest-usable x64 `.pdata`/`UNWIND_INFO` unwinding, preemptive/blocking scheduler (`FXSAVE`/`FXRSTOR`, `TEB64`), `32` sync objects, dual-CR3 child processes, `2,048 B` anonymous stdio pipes, and isolated Ring 3 fault termination (`0xC0000005`) with zero-leak reclamation and same-boot post-fault desktop recovery.
- **PE32+ Win32/CRT Runtime (`671` core exports; `331` locked `v0.4.5` ordinals preserved):**
  - Core DLLs: `KERNEL32.DLL` (`224`), `MSVCRT.DLL` (`238`, per-process `2 MiB` arena), `USER32.DLL` (`156`, pure Ring 3 controls, zero `KeUserModeCallback`, zero `GDI32.DLL` imports), and `GDI32.DLL` (`53`, stateless 2-section `.text` + `.edata` PE).
  - Upstream Wine `10.0` (`LGPL-2.1-or-later`): Reproducibly built offline `SHLWAPI.DLL` and `VERSION.DLL` with corresponding-source packaging and Windows NT parity.
  - Tier 2 MIT DLLs: `15` reproducibly built offline PE64 DLLs (`102` exports) supporting upstream Qt 5.15.2 closure.
- **Display, Desktop & Upstream Applications:** Double-buffered BGA `800x600x32` and modern Virtio 1.0 PCI `virtio-gpu` 2D `800x600x32` compositors with automatic BGA fallback, PS/2 keyboard/mouse, right-click context menu, live CMOS RTC Clock, desktop-launched **APEX DOC STUDIO** (`EXTM28.EXE`), pinned unmodified `XXD.EXE` (`vim` `v9.1.1616`), `MINIGZIP.EXE` (`zlib` `v1.3.2`), `MD2HTML.EXE` (`md4c` `v0.6.0`), and live-qualified ICU-free upstream Qt `5.15.2` (`WO8QT.EXE` + `platforms/qwindows.dll`) on both BGA and `virtio-gpu` 2D.
- **Storage & Independent Boot:** Writable strict-8.3 **FAT32** with read-only VFAT LFN resolution and `O(1)`-pool streaming file reads; writable `e2fsck`-verified **ext2** as the sole supported bootable root partition; 6-page graphical installer wizard; and unmodified GNU GRUB `2.14` ISO-detached disk boot.
- **Qualified QEMU Hardware Scope:** Isolated-peer UDP Realtek RTL8139 networking (`0x10EC:0x8139`, `WRAP=0` 8 KiB RX ring) and playback-only Intel ICH AC'97 audio (`0x8086:0x2415`, 48 kHz stereo `S16_LE`).
- **Reproducible Offline Release Pipeline:** Digest-pinned container double-builds (`Build 1 == Build 2` byte-identical kernel ELF, ISO, disk template, `.tar.gz`, and `.zip`) with all M30, WO 6, M46, M47, M48, and M49 qualification gates running against the exact same immutable release bundle.

## Support Matrix & Boundaries

| Tier | Scope | Boundary |
| :--- | :--- | :--- |
| **Supported & Qualified** | AMD64 kernel (`v0.5.0`) | QEMU VM only; BGA + `virtio-gpu` 2D (`800x600x32`), `671`-export PE32+ runtime (`331` locked `v0.4.5` ordinals), FAT32 (read-only LFN) / `ext2`, GRUB `2.14` installer, isolated-peer UDP RTL8139, playback-only AC'97, Wine `10.0` `SHLWAPI`/`VERSION`, ICU-free Qt `5.15.2` CI qualification. |
| **Deprecated** | Standalone i386 (`x86-32`) kernel | Frozen at `i386-freeze-v0.2.38c` (mirrored in [`SEASONINREVERSES/apex-os-i386`](https://github.com/SEASONINREVERSES/apex-os-i386)); build-only smoke in CI. |
| **Deferred / Unqualified** | Future tracks | Termux GNU Make `4.3+` on-device build (`unqualified` until verified on device), native `libqapex` QPA, full-duplex audio, Ring 3 Winsock TCP/DNS/DHCP/Internet, `ext3`, 32-bit PE32 apps on AMD64. |
| **Out of Scope** | Unsupported paths | exFAT (shelved/removed), 32-bit `.sys` drivers, Linux driver shims, bare-metal physical GPU/hardware guarantees, 3D or dynamic-resize display, arbitrary Windows application compatibility claims. |

## Quick Start

### 1. Run a Pre-Built QEMU VM Bundle
Download a release bundle from [GitHub Releases](https://github.com/SEASONINREVERSES/apex-os/releases) and follow [`docs/QUICKSTART.md`](docs/QUICKSTART.md) for SHA-256 verification, launch scripts (`launch-apex-os.sh` / `launch-apex-os.bat`), and ISO-preview vs. VM-disk installation instructions.

### 2. Build & Boot from Source (Ubuntu x86_64)
AMD64 builds require **GNU Make `4.3+`** (verified on Ubuntu x86_64 in CI; Termux on-device builds are currently `unqualified`).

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

Build AMD64 (default), run host suites, and boot in QEMU:

    make host-check
    make all
    bash tools/build_and_boot_amd64.sh      # headless serial
    bash tools/build_and_boot_amd64_gui.sh  # graphical BGA desktop

## Documentation

- [`docs/QUICKSTART.md`](docs/QUICKSTART.md) — Download, verify, boot, and run the QEMU VM bundle
- [`docs/TROUBLESHOOTING.md`](docs/TROUBLESHOOTING.md) — QEMU setup fixes, disk backup/reset steps, serial logs, and known limitations
- [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md) — AMD64 kernel, PE32+ subsystem, FAT32/ext2 storage, BGA + `virtio-gpu` 2D display, and boot modes
- [`docs/STATUS.md`](docs/STATUS.md) — Component maturity and qualification matrix
- [`docs/ROADMAP.md`](docs/ROADMAP.md) — Current `v0.5.0` status and post-`v0.5.0` engineering tracks
- [`docs/RELEASE_NOTES_v0.5.0.md`](docs/RELEASE_NOTES_v0.5.0.md) — `v0.5.0` release notes and qualification summary
- [`docs/M50_PROMOTION_CHECKLIST.md`](docs/M50_PROMOTION_CHECKLIST.md) — `v0.5.0` exact-bundle qualification gates and licensing audit
- [`docs/CI_POLICY.md`](docs/CI_POLICY.md) & [`docs/RELEASE_PROCESS.md`](docs/RELEASE_PROCESS.md) — Multi-tier CI architecture, ABI enforcement, and immutable-bundle release policy
- [`docs/HISTORY.md`](docs/HISTORY.md) — Historical milestone progression (`M1`–`M50`), earlier published releases (`v0.4.0`–`v0.4.5`), and frozen `i386` baseline records
- [`docs/DOCS_INDEX.md`](docs/DOCS_INDEX.md) — Full index of guides, design specs, policies, and archived milestone reports

## License

Original Apex OS code is licensed under the MIT License ([`LICENSE`](LICENSE)). Active unmodified copyleft components are ReactOS `null.c` (`GPL-2.0-or-later`), GNU GRUB `2.14` (`GPL-3.0-or-later`), and upstream Wine `10.0` selective PE64 DLL sources (`LGPL-2.1-or-later`). Upstream Qt `5.15.2` (`LGPL-3.0-only`) is qualification-only and not shipped in the base release bundle. See [`THIRD_PARTY_LICENSES.md`](THIRD_PARTY_LICENSES.md), [`docs/CREDITS.md`](docs/CREDITS.md), and [`docs/REUSE_POLICY.md`](docs/REUSE_POLICY.md).
