# Apex OS / Ape X Roadmap (`v0.5.1` – `v0.5.2` & Beyond)

This roadmap tracks the completed **`v0.5.1` (`M51`–`M59`)** milestone series, the planned **`v0.5.2`** cycle (Dual Legacy BIOS + UEFI Boot and Interactive MBR/GPT Disk Partitioner & Formatter), and aspirational post-`v0.5.2` goals. Complete historical milestone records (`M1`–`M50`) and earlier published baselines (`v0.4.0`–`v0.5.0`, frozen `i386-freeze-v0.2.38c`) are preserved in [`docs/HISTORY.md`](HISTORY.md).

## Binding Engineering & Distribution Rules

- **AMD64 Sole Active Kernel:** All active kernel work targets **AMD64 (`x86_64`)** (`ARCH ?= amd64`, GNU Make `4.3+`). Standalone i386 remains frozen at `i386-freeze-v0.2.38c` (`42b154e`, mirrored in [`SEASONINREVERSES/apex-os-i386`](https://github.com/SEASONINREVERSES/apex-os-i386)) with build-only smoke in CI.
- **Out-of-the-Box Upstream Bundling (`v0.5.1+`):** Ship all qualified upstream runtime components (Qt `5.15.2`, Wine `10.0` PE64 DLLs, MIT Tier 2 DLLs, MinGW runtime, and future upstream browsers/libraries) directly in the default release disk image with full `GPL-3.0` / `LGPL-3.0` / `LGPL-2.1` / `MPL-2.0` corresponding-source and license compliance.
- **Source-Informed Honesty & Provenance:** Source-informed implementations are never labeled clean-room. Every upstream component is tracked in `third_party/UPSTREAM_MANIFEST.json`, `THIRD_PARTY_LICENSES.md`, and `tools/verify_m31_reuse_controls.py`.
- **ABI & Security Invariants:** Preserve all `331` locked `v0.4.5` core DLL ordinals (WO 5 append-only contract), strict kernel W^X and `EFER.NXE`, zero `KeUserModeCallback()`, and zero-leak Ring 3 teardown (WO 6).
- **Living Operating Manual:** Keep [`docs/APEX_OS_MANUAL.md`](APEX_OS_MANUAL.md) up to date as new drivers, applications, CLI commands, and system requirements evolve.
- **Release Gate Authority:** Merging, `VERSION` bumps, Git tagging, and GitHub Release publication require green single-SHA CI verification and explicit maintainer authorization.

## Completed Release Cycle: `v0.5.1` (`M51` – `M59`)

| Milestone | Scope | Key Deliverables & CI Qualification | Status |
| :--- | :--- | :--- | :--- |
| **M51** | **Out-of-the-Box Integrated Runtime & `512 MiB` Disk** | Expanded release FAT32 disk template (`16 MiB` → `512 MiB`) with ICU-free Qt `5.15.2`, Wine `10.0` `SHLWAPI.DLL`/`VERSION.DLL`, `15` MIT Tier 2 DLLs, MinGW runtime, and `WO8QT.EXE` in `\APEX\QT5\` + `COPYING.LGPL-3.0`, qualified on BGA + `virtio-gpu` 2D ([`docs/M51_INTEGRATED_RUNTIME_DESIGN.md`](M51_INTEGRATED_RUNTIME_DESIGN.md)). | **Complete** (`b607792`, PR #9) |
| **M52** | **Win NT Debugging Suite & Writable VFAT LFN** | Host PE64 import auditor (`tools/apex_deps.py`), `[DBG_LOAD]`, `[ODS]`, `[STUB_HIT]`, `.pdata` crash stack-trace dumper, and full read/write VFAT LFN verified by `fsck.fat -n` ([`docs/M52_DEBUG_LFN_DESIGN.md`](M52_DEBUG_LFN_DESIGN.md)). | **Complete** (`5f15289`, PR #10) |
| **M53** | **Live Internet Connectivity (TCP/DHCP/DNS + Winsock 2)** | Persistent RTL8139 TCP/IPv4 stack (DHCPv4, ARP, RFC 1035 DNS, TCP/UDP syscalls `0x2000..0x200A`) + Ring 3 `WS2_32.DLL` and `IPHLPAPI.DLL` over live QEMU SLIRP ([`docs/M53_LIVE_INTERNET_DESIGN.md`](M53_LIVE_INTERNET_DESIGN.md)). | **Complete** (`2ed86c4`, PR #11) |
| **M54** | **USB `xHCI` Input/Storage + High-Res Display Modes & Clipboard** | PCI `xHCI` 1.1 (`qemu-xhci`), USB HID keyboard/mouse, USB Mass Storage (`BOT`/SCSI) for FAT32 LFN & `ext2`, `1024x768`/`1280x720` display modes, and kernel-backed Win32 Clipboard ([`docs/M54_USB_DISPLAY_CLIPBOARD_DESIGN.md`](M54_USB_DISPLAY_CLIPBOARD_DESIGN.md)). | **Complete** (`2cd7457`, PR #12) |
| **M55** | **Apex File Explorer, Task Manager & `SHELL32.DLL`** | Source-informed `APEXEXP.EXE`, `APEXTMGR.EXE`, `SHELL32.DLL`, and kernel sysmon telemetry syscalls (`0x2020..0x2023`) with protected-PID (`0`/`4`) kill guards ([`docs/M55_EXPLORER_TASKMGR_DESIGN.md`](M55_EXPLORER_TASKMGR_DESIGN.md)). | **Complete** (`be433df`, PR #13) |
| **M56** | **Win NT Binary Compatibility & Crypto Wave** | Kernel ChaCha20 CSPRNG (`0x2024..0x2025`), `BCRYPT.DLL` (CSPRNG + FIPS 180-4 SHA-256), `CRYPT32.DLL`, `NTDLL.DLL`, and `ADVAPI32.DLL` ([`docs/M56_WINNT_COMPAT_WAVE_DESIGN.md`](M56_WINNT_COMPAT_WAVE_DESIGN.md)). | **Complete** (`0909ef8`, PR #14) |
| **M57** | **Browser Bring-Up (`APEXWEB.EXE` + UXP Staging)** | Native Ring 3 HTTP/1.1 + HTML/DOM browser (`APEXWEB.EXE`), `COPYING.MPL-2.0`, and Firefox/UXP staging & import audit tooling ([`docs/M57_BROWSER_BRINGUP_DESIGN.md`](M57_BROWSER_BRINGUP_DESIGN.md)). | **Complete** (`317df81`, PR #15) |
| **M58** | **Full Ring 3 `CMD.EXE` (CP/M–DOS Shell & NT CLI)** | Windows-familiar CP/M–DOS command processor, `.bat`/`.cmd` scripting, `>`/`>>` redirection, `%VAR%` expansion, `TASKLIST`, `TASKKILL`, `IPCONFIG`, and `APEXCTL` ([`docs/M58_CMD_DOS_SHELL_DESIGN.md`](M58_CMD_DOS_SHELL_DESIGN.md)). | **Complete** (`e70e759`, PR #16) |
| **M59** | **ATAPI CD-ROM & Read-Only ISO9660 (`D:\`)** | ATAPI PIO CD-ROM driver (`0x170`/`0x1F0`, SCSI `READ(12)`) and read-only ISO9660 filesystem mounted as `D:\` for both kernel and Ring 3 Win32 user space ([`docs/M59_ATAPI_CDROM_ISO9660_DESIGN.md`](M59_ATAPI_CDROM_ISO9660_DESIGN.md)). | **Complete** (`b59a2eb`, PR #17) |

## Planned `v0.5.2` Release Goals

- **Dual Legacy BIOS + UEFI Boot:**
  - **Hybrid ISO + OVMF CI Gate:** Add Multiboot2 (`0xE85250D6`) alongside Multiboot v1 (`0x1BADB002`), expand early direct mapping to `4 GiB`, add `drivers/video/gop_fb.c` (`uefi-gop` linear framebuffer), pass Multiboot2 ACPI RSDP to `drivers/acpi/acpi_pm.c`, and build a hybrid BIOS + UEFI ISO using unmodified GNU GRUB `2.14` (`i386-pc` + `x86_64-efi` `\EFI\BOOT\BOOTX64.EFI`) verified under both QEMU BIOS and QEMU `OVMF` in CI.
  - **Installer GPT + ESP UEFI Disk Boot:** Add GPT + FAT32 EFI System Partition (`\EFI\BOOT\BOOTX64.EFI` + `grub.cfg`) + `ext2` root (plus optional `EF02` BIOS Boot Partition) to `base/setup/install_engine.c` alongside Legacy MBR.
- **Interactive MBR/GPT Disk Partitioner & Formatter:**
  - Ring 3 `DISKPART.EXE` CLI utility and an interactive partition/format screen in the graphical installer (`inst-gui`) so users can inspect disks, create/resize/delete MBR & GPT partitions, and format FAT32 / `ext2` target volumes before installation.

## Aspirational Post-`v0.5.2` Tracks

- **KDE Plasma-Inspired / Ported Modular Desktop:** Build a highly customizable, modular desktop shell (configurable panels, applets/widgets/plasmoids, themes, and layouts) over Qt `5.15.2` and Apex OS's native `win32k.sys` windowing engine (without X11 or Wayland).
- **Broader Hardware & Filesystem Support:** AHCI/NVMe storage, `virtio-net` / gigabit NICs, `ext3`/`ext4` journaling, NTFS read support, native `libqapex` QPA plugin, full-duplex audio capture, PE32-on-AMD64 (`W1`–`W4`) 32-bit compatibility ([`docs/PE32_ON_AMD64_COMPATIBILITY_PLAN.md`](PE32_ON_AMD64_COMPATIBILITY_PLAN.md)), and Termux GNU Make `4.3+` on-device build qualification.
- **Out of Scope:** exFAT (shelved/removed at `d17fef7`), 32-bit `.sys` drivers, Linux driver shims, and unverified bare-metal hardware guarantees.
