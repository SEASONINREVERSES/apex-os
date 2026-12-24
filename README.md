# Paragon OS

**Paragon OS (Paragon)** is an MIT-licensed **AMD64** NT-oriented operating system written in C and Assembly ([`SEASONINREVERSES/paragon-os`](https://github.com/SEASONINREVERSES/paragon-os)). At **`v0.5.3`**, it boots in QEMU (both Legacy BIOS and 64-bit UEFI OVMF GPT/ESP) with a custom AMD64 Long Mode kernel, a `512 MiB` out-of-the-box integrated runtime (ICU-free upstream Qt `5.15.2`, Wine `10.0` PE64 DLLs, and `15` MIT Tier 2 DLLs), a triple-backend `virtio-gpu` 2D / UEFI GOP / BGA bitmap desktop (`800x600`, `1024x768`, `1280x720`), unified `apex_blk`/`apex_vol` storage (SATA/AHCI, NVMe 1.4, VirtIO-SCSI, IDE ATA/ATAPI, USB xHCI MSC, MBR/GPT + `DISKPART.EXE`, writable VFAT LFN FAT32, `ext2` root, read-only ISO9660 `D:\`), live SLIRP TCP/IPv4 Internet networking (`WS2_32.DLL` / `IPHLPAPI.DLL`), Win32 Clipboard, native Ring 3 `WINLOGON.EXE` + decoupled `PRGNDESK.EXE` shell, File Explorer (`APEXEXP.EXE`), Task Manager (`APEXTMGR.EXE`), full Ring 3 CP/M–DOS `CMD.EXE`, a stepping-stone HTTP/HTML browser (`APEXWEB.EXE`), ChaCha20 CSPRNG (`BCRYPT`/`CRYPT32`/`NTDLL`/`ADVAPI32`), and a Win NT PE64 debugging & out-of-process crash capture suite.

Original Paragon OS code is MIT-licensed; source-informed components follow repository provenance tracking and are not labeled clean-room. Active copyleft/weak-copyleft components are unmodified GNU GRUB `2.14` (`GPL-3.0-or-later`), unmodified ReactOS `null.c` (`GPL-2.0-or-later`), unmodified upstream Wine `10.0` Ring 3 PE64 DLL sources (`LGPL-2.1-or-later`), upstream ICU-free Qt `5.15.2` (`LGPL-3.0-only`), and MPL-2.0 browser staging notices (`COPYING.MPL-2.0`).

## Architecture & Verified Capabilities (`v0.5.3`)

- **AMD64 Long Mode Kernel & NT Fundamentals (M65–M68):** 4-level PML4 paging with strict W^X, `EFER.NXE`, and `4 GiB` early direct map; per-process VAD tree, 4-state PFN (`Free`/`Zeroed`/`Active`/`Standby`), dynamic slab Process Heap, shared Section Objects (`CreateFileMapping`/`MapViewOfFile` COW & demand-zero), 4-byte ASCII kernel Pool Tagging, `ERESOURCE` reader/writer locks with hierarchy checks, I/O Completion Ports (IOCP), WDM PDO→FDO lifecycle, opt-in Kernel Verifier, `O(1)` PE64 export hint-index lookup + `.local` probing, `O(1)`-pool page-backed streaming PE64 loader (`>= 34 MiB`), `2.5 GiB` rebase arena, `256 KiB` Ring 3 guard-page stacks, `64`-module loader table, topological `DllMain`, PE32+ static TLS dir 9, guest-usable x64 `.pdata`/`UNWIND_INFO` unwinding, ChaCha20 CSPRNG (`RDRAND` + `RDTSC`), preemptive/blocking scheduler (`FXSAVE`/`FXRSTOR`, `TEB64`, RDTSC cycle accounting), dual-CR3 child processes, Lucovsky 1st/2nd-chance SEH, and out-of-process crash capture (`'MDMP'` 128 KiB header) with zero-leak reclamation (`0xC0000005`).
- **PE32+ Win32/CRT & NT Compatibility Runtime (`11` locked WO 5 DLL contracts, `782` total exports preserving all `331` `v0.4.5` ordinals):**
  - Core DLLs: `KERNEL32.DLL` (`234`), `MSVCRT.DLL` (`238`), `USER32.DLL` (`172`; pure Ring 3 controls + kernel-backed Win32 Clipboard + per-thread input queues with key-up headroom + shell contracts), `GDI32.DLL` (`53`; stateless 2-section `.text` + `.edata` PE backed by a 1,024-slot per-process Shadow GDI table, zero-copy DIBs & integer ARGB compositing).
  - System, Crypto, Network & Shell DLLs: `WS2_32.DLL` (`27`), `ADVAPI32.DLL` (`13`), `CRYPT32.DLL` (`13`), `NTDLL.DLL` (`11`), `SHELL32.DLL` (`10`), `BCRYPT.DLL` (`8`; CSPRNG + FIPS 180-4 SHA-256), and `IPHLPAPI.DLL` (`3`).
  - Upstream Wine `10.0` (`LGPL-2.1-or-later`): Reproducibly built offline `SHLWAPI.DLL` and `VERSION.DLL` with Windows NT parity.
  - Upstream ICU-Free Qt `5.15.2` (`LGPL-3.0-only`) & Tier 2 MIT DLLs: Integrated out-of-the-box in `\APEX\QT5\` (`Qt5Core`/`Gui`/`Widgets`, `platforms\qwindows.dll`, `15` MIT Tier 2 DLLs, `WO8QT.EXE`) on both BGA and `virtio-gpu` 2D.
- **Desktop, Ring 3 Shell Decoupling, Core Apps & CLI:**
  - Double-buffered PCI `virtio-gpu` 2D, UEFI GOP, and BGA compositors at `800x600`, `1024x768`, and `1280x720` (32-bpp) with automatic fallback, PS/2 + USB xHCI HID keyboard/mouse, and Win32 Clipboard (`CF_TEXT` / `CF_UNICODETEXT`).
  - Decoupled Ring 3 session & shell: **`WINLOGON.EXE`** crash-only supervisor (clean exits stop, abnormal crashes respawn up to 2x with deterministic teardown, >=3 crashes fall back to `CMD.EXE`, swappable `Shell=` with `LastKnownGood` rollback) + **`PRGNDESK.EXE`** decoupled Ring 3 desktop shell.
  - Native Ring 3 apps: **File Explorer** (`APEXEXP.EXE`), **Task Manager** (`APEXTMGR.EXE`), **`DISKPART.EXE`** (MBR/GPT partitioner & FAT32/`ext2` formatter), full CP/M–DOS **`CMD.EXE`** (`.bat` scripting, `>`/`>>`, `%VAR%`, `TASKLIST`, `TASKKILL`, `IPCONFIG`, `APEXCTL`), **HTTP/HTML Browser** (`APEXWEB.EXE` + UXP `MPL-2.0` staging), **APEX DOC STUDIO** (`EXTM28.EXE`), and pinned unmodified `XXD.EXE`, `MINIGZIP.EXE`, `MD2HTML.EXE`.
- **Storage, Optical & Dual BIOS / UEFI Boot:**
  - Unified `apex_blk` / `apex_vol` storage stack covering **SATA/AHCI 1.3.1** (`-machine q35` `ich9-ahci`), **NVMe 1.4** (ACPI `MCFG` / PCIe ECAM + MSI-X affinity), **VirtIO-SCSI 1.0+** (`drivers/storage/scsi_core.c`), **IDE ATA/ATAPI**, and **USB xHCI Mass Storage**.
  - **Dual Legacy BIOS (Multiboot v1) + 64-bit UEFI OVMF (Multiboot2 + GOP + ACPI RSDP)** boot from a single hybrid GNU GRUB `2.14` ISO, plus full **ISO-detached UEFI GPT/ESP installed-disk boot** on both SATA/AHCI and NVMe (`sgdisk --verify`, `fsck.fat -n -v`, `e2fsck -fn` verified).
  - `512 MiB` integrated **FAT32** disk (`C:\`) with full **read/write VFAT LFN**, writable **`ext2`** bootable root, and read-only **ATAPI ISO9660 CD-ROM (`D:\`)**.
- **Live Internet Networking & Audio:** Persistent RTL8139 (`0x10EC:0x8139`) TCP/IPv4 stack with DHCPv4, ARP, RFC 1035 DNS, and Ring 3 WinSock2 over QEMU SLIRP (`-netdev user`), plus playback-only Intel ICH AC'97 audio (`0x8086:0x2415`, 48 kHz stereo `S16_LE`).
- **Win NT PE64 Debugging Suite:** Host pre-flight import auditor (`tools/apex_deps.py`), in-guest `[DBG_LOAD]` module-base telemetry, `[ODS]` `OutputDebugString`, `[STUB_HIT]` fallback tracing, `.pdata`-backed `[DBG_CRASH]` / `[DBG_FRAME]` stack traces, and out-of-process `'MDMP'` minidump capture.
- **Reproducible Offline CI & Release Pipeline:** `28` automated CI qualification gates (plus Nightly and Release Candidate workflows) covering host ASan+UBSan suites, live QEMU BGA + `virtio-gpu` 2D + UEFI OVMF Q35 boots, AHCI/NVMe/VirtIO-SCSI storage, Wine/Qt/Debug/Network/USB/Apps/Crypto/Browser/CMD/ATAPI/M65–M68 verification, and digest-pinned double-builds.

## Support Matrix & Boundaries

| Tier | Scope | Boundary |
| :--- | :--- | :--- |
| **Supported & Qualified** | AMD64 kernel (`v0.5.3`) | QEMU VM (`x86_64`, `-machine pc` Legacy BIOS & `-machine q35` 64-bit UEFI OVMF); `virtio-gpu` 2D / UEFI GOP / BGA (`800x600`/`1024x768`/`1280x720`), `512 MiB` integrated Qt `5.15.2` + Wine `10.0` + Tier 2 runtime, `apex_blk`/`apex_vol` (AHCI, NVMe, VirtIO-SCSI, ATA/ATAPI, USB MSC, MBR/GPT, `DISKPART.EXE`, VFAT LFN FAT32, `ext2`, read-only ISO9660 `D:\`), live SLIRP RTL8139 TCP/DHCP/DNS + `WS2_32.DLL`, `WINLOGON.EXE` + `PRGNDESK.EXE`, `APEXEXP.EXE`, `APEXTMGR.EXE`, `CMD.EXE`, `APEXWEB.EXE`, `BCRYPT`/`CRYPT32`/`NTDLL`/`ADVAPI32`, M65–M68 NT fundamentals, playback-only AC'97, GRUB `2.14` Legacy BIOS & UEFI GPT/ESP installer. |
| **Deprecated** | Standalone i386 (`x86-32`) kernel | Frozen at `i386-freeze-v0.2.38c` (mirrored in [`SEASONINREVERSES/paragon-os-i386`](https://github.com/SEASONINREVERSES/paragon-os-i386)); build-only smoke in CI. |
| **Planned (`v0.5.4+` & Future)** | Next milestones | Modular Qt `5.15.2` + Breeze `QStyle` desktop shell (`PARAGONSHELL.EXE`) over native `win32k.sys`, **Paragon Browser** (UXP/Goanna Win64 integration), software OpenGL fallback (`v0.5.6+`: Mesa Gallium `softpipe` PoC -> `llvmpipe`), hardware-accelerated 3D (`v0.6.x+`: strictly **x86_64 Linux + KVM** hosts via `virtio-gpu-gl` Venus+Zink / VirGL), `virtio-net`, `ext3` journaling, full-duplex audio, and PE32-on-AMD64 apps. |
| **Out of Scope** | Unsupported paths | `exFAT` (shelved/removed), Android / Termux / mobile container host support or 3D acceleration, 32-bit `.sys` drivers, Linux driver shims, unverified bare-metal GPU/hardware guarantees, arbitrary Windows application compatibility claims. |

## Quick Start

### 1. Read the Operating & Developer Manual
Start with **[`docs/PARAGON_OS_MANUAL.md`](docs/PARAGON_OS_MANUAL.md)** for **minimum & recommended system requirements** (projected bare-metal & current QEMU VM specs), UEFI/GPT `DISKPART.EXE`, File Manager, Task Manager, `CMD.EXE`, M65–M68 diagnostics, networking, testing/debugging native Windows NT PE64 binaries, and QEMU troubleshooting.

### 2. Run a Pre-Built QEMU VM Bundle
Download a release bundle from [GitHub Releases](https://github.com/SEASONINREVERSES/paragon-os/releases) and follow [`docs/QUICKSTART.md`](docs/QUICKSTART.md) for SHA-256 verification and launch scripts (`launch-apex-os.sh` / `launch-apex-os.bat`).

### 3. Build & Boot from Source (Ubuntu x86_64)
AMD64 builds require **GNU Make `4.3+`** on Linux `x86_64` (verified on Ubuntu `x86_64` in CI).

Install dependencies:

    sudo apt-get install -y make gcc-multilib gcc-mingw-w64-x86-64 nasm mtools \
      dosfstools e2fsprogs grub-pc-bin grub-efi-amd64-bin ovmf xorriso \
      qemu-system-x86 python3 python3-pil python3-yaml fonts-dejavu-core \
      adwaita-icon-theme zlib1g-dev curl gnupg gdisk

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

- **[`docs/PARAGON_OS_MANUAL.md`](docs/PARAGON_OS_MANUAL.md)** — **Operating & Developer Manual (`v0.5.3`)** (System Requirements, UEFI/GPT & `DISKPART.EXE`, File Manager, Task Manager, `CMD.EXE`, M65–M68 Diagnostics, Networking, Debugging Native Windows Binaries, QEMU Troubleshooting)
- [`docs/QUICKSTART.md`](docs/QUICKSTART.md) — Download, verify, boot, and run the QEMU VM bundle (`v0.5.3`)
- [`docs/TROUBLESHOOTING.md`](docs/TROUBLESHOOTING.md) — QEMU setup fixes, disk backup/reset steps, serial logs, and known limitations (`v0.5.3`)
- [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md) — AMD64 kernel, M65–M68 NT fundamentals, PE32+ subsystem, `apex_blk` storage, `virtio-gpu` 2D / GOP / BGA display, and Dual BIOS/UEFI boot
- [`docs/STATUS.md`](docs/STATUS.md) — Component maturity and qualification matrix (`v0.5.3`)
- [`docs/ROADMAP.md`](docs/ROADMAP.md) — Completed `v0.5.1`–`v0.5.3` (`M51`–`M68`) and post-`v0.5.3` roadmap (including x86_64-only 3D/OpenGL scope)
- [`docs/RELEASE_NOTES_v0.5.3.md`](docs/RELEASE_NOTES_v0.5.3.md) — `v0.5.3` NT Fundamentals Overhaul (`M65`–`M68`) release notes
- [`docs/RELEASE_NOTES_v0.5.2.md`](docs/RELEASE_NOTES_v0.5.2.md) — `v0.5.2` Storage, Volume Management & UEFI GPT Overhaul (`M61`–`M64`) release notes
- [`docs/CI_POLICY.md`](docs/CI_POLICY.md) & [`docs/RELEASE_PROCESS.md`](docs/RELEASE_PROCESS.md) — Multi-tier CI architecture (`28` gates + Nightly + RC), ABI enforcement, and immutable-bundle release policy
- [`docs/HISTORY.md`](docs/HISTORY.md) — Historical milestone progression (`M1`–`M68`), published releases (`v0.4.0`–`v0.5.3`), and frozen `i386` baseline records
- [`docs/DOCS_INDEX.md`](docs/DOCS_INDEX.md) — Full index of guides, design specs, policies, and archived milestone reports

## License

Original Paragon OS code is licensed under the MIT License ([`LICENSE`](LICENSE)). Active third-party copyleft/weak-copyleft components are ReactOS `null.c` (`GPL-2.0-or-later`), GNU GRUB `2.14` (`GPL-3.0-or-later`), upstream Wine `10.0` selective PE64 DLL sources (`LGPL-2.1-or-later`), upstream ICU-free Qt `5.15.2` (`LGPL-3.0-only`), and UXP browser staging notices (`MPL-2.0`). See [`THIRD_PARTY_LICENSES.md`](THIRD_PARTY_LICENSES.md), [`docs/CREDITS.md`](docs/CREDITS.md), and [`docs/REUSE_POLICY.md`](docs/REUSE_POLICY.md).
