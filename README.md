# Paragon OS

**Paragon OS (Paragon)** is an MIT-licensed **AMD64** NT-oriented operating system written in C and Assembly ([`SEASONINREVERSES/paragon-os`](https://github.com/SEASONINREVERSES/paragon-os)). At **`v0.5.3`**, it boots in QEMU with a custom AMD64 Long Mode kernel, a `512 MiB` out-of-the-box integrated runtime (ICU-free upstream Qt `5.15.2`, Wine `10.0` PE64 DLLs, and `15` MIT Tier 2 DLLs), a dual-backend BGA + PCI `virtio-gpu` 2D bitmap desktop (`800x600`, `1024x768`, `1280x720`), writable VFAT LFN FAT32, `ext2` root, read-only ATAPI ISO9660 CD-ROM (`D:\`), live SLIRP TCP/IPv4 Internet networking (`WS2_32.DLL` / `IPHLPAPI.DLL`), USB xHCI HID & Mass Storage, Win32 Clipboard, native File Explorer (`APEXEXP.EXE`), Task Manager (`APEXTMGR.EXE`), full Ring 3 CP/M–DOS `CMD.EXE`, a stepping-stone HTTP/HTML browser (`APEXWEB.EXE`), ChaCha20 CSPRNG (`BCRYPT`/`CRYPT32`/`NTDLL`/`ADVAPI32`), and a Win NT PE64 debugging suite.

Original Paragon OS code is MIT-licensed; source-informed components follow repository provenance tracking and are not labeled clean-room. Active copyleft/weak-copyleft components are unmodified GNU GRUB `2.14` (`GPL-3.0-or-later`), unmodified ReactOS `null.c` (`GPL-2.0-or-later`), unmodified upstream Wine `10.0` Ring 3 PE64 DLL sources (`LGPL-2.1-or-later`), upstream ICU-free Qt `5.15.2` (`LGPL-3.0-only`), and MPL-2.0 browser staging notices (`COPYING.MPL-2.0`).

## Architecture & Verified Capabilities (`v0.5.3`)

- **AMD64 Long Mode Kernel:** 4-level PML4 paging with strict W^X and `EFER.NXE`, `2 MiB` global kernel pool (`POOL64_SIZE`), `O(1)`-pool page-backed streaming PE64 loader (`>= 34 MiB`), `2.5 GiB` rebase arena, `256 KiB` Ring 3 stacks, `64`-module loader table, topological `DllMain`, PE32+ static TLS dir 9, guest-usable x64 `.pdata`/`UNWIND_INFO` unwinding, ChaCha20 CSPRNG (`RDRAND` + `RDTSC`), preemptive/blocking scheduler (`FXSAVE`/`FXRSTOR`, `TEB64`), dual-CR3 child processes, and isolated Ring 3 fault containment (`0xC0000005`) with zero-leak reclamation and same-boot post-fault desktop recovery.
- **PE32+ Win32/CRT & NT Compatibility Runtime (`331` locked `v0.4.5` ordinals preserved):**
  - Core DLLs: `KERNEL32.DLL`, `MSVCRT.DLL` (per-process `2 MiB` arena), `USER32.DLL` (pure Ring 3 controls + kernel-backed Win32 Clipboard), `GDI32.DLL` (stateless 2-section `.text` + `.edata` PE).
  - System, Crypto, Network & Shell DLLs: `SHELL32.DLL`, `WS2_32.DLL`, `IPHLPAPI.DLL`, `BCRYPT.DLL` (CSPRNG + FIPS 180-4 SHA-256), `CRYPT32.DLL` (cert store, Base64, DPAPI envelope), `NTDLL.DLL`, and `ADVAPI32.DLL`.
  - Upstream Wine `10.0` (`LGPL-2.1-or-later`): Reproducibly built offline `SHLWAPI.DLL` and `VERSION.DLL` with Windows NT parity.
  - Upstream ICU-Free Qt `5.15.2` (`LGPL-3.0-only`) & Tier 2 MIT DLLs: Integrated out-of-the-box in `\APEX\QT5\` (`Qt5Core`/`Gui`/`Widgets`, `platforms\qwindows.dll`, `15` MIT Tier 2 DLLs, `WO8QT.EXE`) on both BGA and `virtio-gpu` 2D.
- **Desktop, Core Applications & CLI:**
  - Double-buffered BGA and PCI `virtio-gpu` 2D compositors at `800x600`, `1024x768`, and `1280x720` (32-bpp) with automatic BGA fallback, PS/2 + USB xHCI HID keyboard/mouse, and Win32 Clipboard (`CF_TEXT` / `CF_UNICODETEXT`).
  - Native Ring 3 apps: **File Explorer** (`APEXEXP.EXE`), **Task Manager** (`APEXTMGR.EXE`), full CP/M–DOS **`CMD.EXE`** (`.bat` scripting, `>`/`>>`, `%VAR%`, `TASKLIST`, `TASKKILL`, `IPCONFIG`, `APEXCTL`), **HTTP/HTML Browser** (`APEXWEB.EXE` + UXP `MPL-2.0` staging), **APEX DOC STUDIO** (`EXTM28.EXE`), and pinned unmodified `XXD.EXE`, `MINIGZIP.EXE`, `MD2HTML.EXE`.
- **Storage, Optical & Independent Boot:**
  - `512 MiB` integrated **FAT32** disk (`C:\`) with full **read/write VFAT LFN** (`fsck.fat -n` verified), writable `e2fsck`-verified **`ext2`** bootable root via the 6-page graphical installer + unmodified GNU GRUB `2.14` ISO-detached boot, **USB xHCI Mass Storage** (FAT32 LFN & `ext2`), and **ATAPI CD-ROM + Read-Only ISO9660 (`D:\`)** accessible to both kernel and Ring 3 user space.
- **Live Internet Networking & Audio:** Persistent RTL8139 (`0x10EC:0x8139`) TCP/IPv4 stack with DHCPv4, ARP, RFC 1035 DNS, and Ring 3 WinSock2 over QEMU SLIRP (`-netdev user`), plus playback-only Intel ICH AC'97 audio (`0x8086:0x2415`, 48 kHz stereo `S16_LE`).
- **Win NT PE64 Debugging Suite:** Host pre-flight import auditor (`tools/apex_deps.py`), in-guest `[DBG_LOAD]` module-base telemetry, `[ODS]` `OutputDebugString`, `[STUB_HIT]` fallback tracing, and `.pdata`-backed `[DBG_CRASH]` / `[DBG_FRAME]` stack traces.
- **NT Fundamentals & Ring 3 Shell Decoupling (M65–M68):** Per-process VAD tree, 4-state PFN, slab Process Heap, shared Section Objects (COW/demand-zero), `ERESOURCE` reader/writer locks, IOCP, WDM PDO→FDO lifecycle, 1,024-slot per-process Shadow GDI table with zero-copy DIBs & integer ARGB compositing, per-thread input queues with key-up headroom, `WINLOGON.EXE` crash-only supervisor + `PRGNDESK.EXE` decoupled Ring 3 desktop shell, Lucovsky 1st/2nd-chance SEH, and out-of-process crash capture (`'MDMP'` 128 KiB header).
- **Reproducible Offline CI & Release Pipeline:** `28` automated CI qualification gates covering host ASan+UBSan suites, live QEMU BGA + `virtio-gpu` 2D boots, Wine/Qt/Debug/Network/USB/Apps/Crypto/Browser/CMD/ATAPI verification, and digest-pinned double-builds.

## Support Matrix & Boundaries

| Tier | Scope | Boundary |
| :--- | :--- | :--- |
| **Supported & Qualified** | AMD64 kernel (`v0.5.1`) | QEMU VM (`x86_64`); BGA + `virtio-gpu` 2D (`800x600`/`1024x768`/`1280x720`), `512 MiB` integrated Qt `5.15.2` + Wine `10.0` + Tier 2 runtime, writable VFAT LFN FAT32 / `ext2` / USB MSC / read-only ATAPI ISO9660 (`D:\`), live SLIRP RTL8139 TCP/DHCP/DNS + `WS2_32.DLL`, `APEXEXP.EXE`, `APEXTMGR.EXE`, `CMD.EXE`, `APEXWEB.EXE`, `BCRYPT`/`CRYPT32`/`NTDLL`/`ADVAPI32`, playback-only AC'97, GRUB `2.14` Legacy BIOS installer. |
| **Deprecated** | Standalone i386 (`x86-32`) kernel | Frozen at `i386-freeze-v0.2.38c` (mirrored in [`SEASONINREVERSES/paragon-os-i386`](https://github.com/SEASONINREVERSES/paragon-os-i386)); build-only smoke in CI. |
| **Planned (`v0.5.2` & Future)** | Next milestones | Dual Legacy BIOS + UEFI boot (GRUB `2.14` Multiboot2 + GOP + OVMF CI), interactive MBR/GPT disk partitioner & formatter (`DISKPART.EXE` + GUI installer screen), KDE Plasma-inspired/ported modular desktop over Qt `5.15.2` + native `win32k.sys`, native `libqapex` QPA, full-duplex audio, PE32-on-AMD64 apps, Termux on-device build qualification. |
| **Out of Scope** | Unsupported paths | exFAT (shelved/removed), 32-bit `.sys` drivers, Linux driver shims, unverified bare-metal GPU/hardware guarantees, 3D or arbitrary Windows application compatibility claims. |

## Quick Start

### 1. Read the Operating & Developer Manual
Start with **[`docs/PARAGON_OS_MANUAL.md`](docs/PARAGON_OS_MANUAL.md)** for **minimum & recommended system requirements** (projected bare-metal & current QEMU VM specs), File Manager, Task Manager, `CMD.EXE`, networking, testing/debugging native Windows NT PE64 binaries, and QEMU troubleshooting.

### 2. Run a Pre-Built QEMU VM Bundle
Download a release bundle from [GitHub Releases](https://github.com/SEASONINREVERSES/paragon-os/releases) and follow [`docs/QUICKSTART.md`](docs/QUICKSTART.md) for SHA-256 verification and launch scripts (`launch-apex-os.sh` / `launch-apex-os.bat`).

### 3. Build & Boot from Source (Ubuntu x86_64)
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

- **[`docs/PARAGON_OS_MANUAL.md`](docs/PARAGON_OS_MANUAL.md)** — **Operating & Developer Manual** (System Requirements, File Manager, Task Manager, `CMD.EXE`, Networking, Debugging Native Windows Binaries, QEMU Troubleshooting)
- [`docs/QUICKSTART.md`](docs/QUICKSTART.md) — Download, verify, boot, and run the QEMU VM bundle
- [`docs/TROUBLESHOOTING.md`](docs/TROUBLESHOOTING.md) — QEMU setup fixes, disk backup/reset steps, serial logs, and known limitations
- [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md) — AMD64 kernel, PE32+ subsystem, FAT32/ext2/ISO9660 storage, BGA + `virtio-gpu` 2D display, and boot modes
- [`docs/STATUS.md`](docs/STATUS.md) — Component maturity and qualification matrix (`v0.5.1`)
- [`docs/ROADMAP.md`](docs/ROADMAP.md) — Completed `v0.5.1` (`M51`–`M59`), planned `v0.5.2` (UEFI + interactive disk partitioning), and post-`v0.5.2` roadmap
- [`docs/RELEASE_NOTES_v0.5.2.md`](docs/RELEASE_NOTES_v0.5.2.md) — `v0.5.2` Storage, Volume Management & UEFI GPT Overhaul release notes
- [`docs/RELEASE_NOTES_v0.5.1.md`](docs/RELEASE_NOTES_v0.5.1.md) — `v0.5.1` release notes and qualification summary
- [`docs/CI_POLICY.md`](docs/CI_POLICY.md) & [`docs/RELEASE_PROCESS.md`](docs/RELEASE_PROCESS.md) — Multi-tier CI architecture, ABI enforcement, and immutable-bundle release policy
- [`docs/HISTORY.md`](docs/HISTORY.md) — Historical milestone progression (`M1`–`M50`), earlier published releases (`v0.4.0`–`v0.5.0`), and frozen `i386` baseline records
- [`docs/DOCS_INDEX.md`](docs/DOCS_INDEX.md) — Full index of guides, design specs, policies, and archived milestone reports

## License

Original Paragon OS code is licensed under the MIT License ([`LICENSE`](LICENSE)). Active third-party copyleft/weak-copyleft components are ReactOS `null.c` (`GPL-2.0-or-later`), GNU GRUB `2.14` (`GPL-3.0-or-later`), upstream Wine `10.0` selective PE64 DLL sources (`LGPL-2.1-or-later`), upstream ICU-free Qt `5.15.2` (`LGPL-3.0-only`), and UXP browser staging notices (`MPL-2.0`). See [`THIRD_PARTY_LICENSES.md`](THIRD_PARTY_LICENSES.md), [`docs/CREDITS.md`](docs/CREDITS.md), and [`docs/REUSE_POLICY.md`](docs/REUSE_POLICY.md).
