# Paragon OS Roadmap (`v0.5.3` & Beyond)

This roadmap tracks the completed **`v0.5.1` (`M51`–`M59`)**, **`v0.5.1.1` (`M60`–`M60.5`)**, **`v0.5.2` (`M61`–`M64`)**, and **`v0.5.3` (`M65`–`M68`)** milestone series, along with post-`v0.5.3` development tracks. Complete historical milestone records (`M1`–`M50`) and earlier published baselines (`v0.4.0`–`v0.5.0`, frozen `i386-freeze-v0.2.38c`) are preserved in [`docs/HISTORY.md`](HISTORY.md).

## Binding Engineering & Distribution Rules

- **AMD64 Sole Active Kernel:** All active kernel work targets **AMD64 (`x86_64`)** (`ARCH ?= amd64`, GNU Make `4.3+`). Standalone i386 remains frozen at `i386-freeze-v0.2.38c` (`42b154e`, mirrored in [`SEASONINREVERSES/paragon-os-i386`](https://github.com/SEASONINREVERSES/paragon-os-i386)) with build-only smoke in CI.
- **Out-of-the-Box Upstream Bundling (`v0.5.1+`):** Ship all qualified runtime components (11 core/subsystem PE64 DLLs, Ring 3 utility suite, Qt `5.15.2`, Wine `10.0` PE64 DLLs, MIT Tier 2 DLLs, and MinGW runtime) directly in the default release disk image via a single declarative staging manifest (`tools/release_payload_manifest.json`) with full `GPL-3.0` / `GPL-2.0` / `LGPL-3.0` / `LGPL-2.1` / `MPL-2.0` compliance.
- **Source-Informed Honesty & Provenance:** Source-informed implementations are never labeled clean-room. Every upstream component is tracked in `third_party/UPSTREAM_MANIFEST.json`, `THIRD_PARTY_LICENSES.md`, and `tools/verify_m31_reuse_controls.py`.
- **ABI & Security Invariants:** Preserve all `331` locked `v0.4.5` core DLL ordinals plus append-only WO 5 contracts across all 11 PE64 DLLs (`782` locked exports at `v0.5.3`), strict kernel W^X and `EFER.NXE`, zero Ring 0 FP/SSE instructions, zero `KeUserModeCallback()`, and zero-leak Ring 3 teardown (WO 6).
- **3D & OpenGL Host Scope Policy:** Software OpenGL (`v0.5.6+`) targets Mesa Gallium `softpipe` PoC followed by `llvmpipe`. Hardware-accelerated 3D (`v0.6.x+`) targets strictly **x86_64 Linux + KVM** hosts (`virtio-gpu-gl`, Venus+Zink primary, VirGL secondary). Android / Termux / mobile container hosts are explicitly out of official scope.
- **Living Operating Manual:** Keep [`docs/PARAGON_OS_MANUAL.md`](PARAGON_OS_MANUAL.md) up to date as new drivers, applications, CLI commands, and system requirements evolve.
- **Release Gate Authority:** Merging, `VERSION` bumps, Git tagging, and GitHub Release publication require green single-SHA CI verification and explicit maintainer authorization.

## Completed Release Cycle: `v0.5.1` (`M51` – `M59`)

| Milestone | Scope | Key Deliverables & CI Qualification | Status |
| :--- | :--- | :--- | :--- |
| **M51** | **Out-of-the-Box Integrated Runtime & `512 MiB` Disk** | Expanded release FAT32 disk template (`16 MiB` → `512 MiB`) with ICU-free Qt `5.15.2`, Wine `10.0` `SHLWAPI.DLL`/`VERSION.DLL`, `15` MIT Tier 2 DLLs, MinGW runtime, and `WO8QT.EXE` in `\APEX\QT5\` + `COPYING.LGPL-3.0`, qualified on BGA + `virtio-gpu` 2D ([`docs/M51_INTEGRATED_RUNTIME_DESIGN.md`](M51_INTEGRATED_RUNTIME_DESIGN.md)). | **Complete** (`b607792`, PR #9) |
| **M52** | **Win NT Debugging Suite & Writable VFAT LFN** | Host PE64 import auditor (`tools/apex_deps.py`), `[DBG_LOAD]`, `[ODS]`, `[STUB_HIT]`, `.pdata` crash stack-trace dumper, and full read/write VFAT LFN verified by `fsck.fat -n` ([`docs/M52_DEBUG_LFN_DESIGN.md`](M52_DEBUG_LFN_DESIGN.md)). | **Complete** (`5f15289`, PR #10) |
| **M53** | **Live Internet Connectivity (TCP/DHCP/DNS + Winsock 2)** | Persistent RTL8139 TCP/IPv4 stack (DHCPv4, ARP, RFC 1035 DNS, TCP/UDP syscalls `0x2000..0x200A`) + Ring 3 `WS2_32.DLL` and `IPHLPAPI.DLL` over live QEMU SLIRP ([`docs/M53_LIVE_INTERNET_DESIGN.md`](M53_LIVE_INTERNET_DESIGN.md)). | **Complete** (`2ed86c4`, PR #11) |
| **M54** | **USB `xHCI` Input/Storage + High-Res Display Modes & Clipboard** | PCI `xHCI` 1.1 (`qemu-xhci`), USB HID keyboard/mouse, USB Mass Storage (`BOT`/SCSI) for FAT32 LFN & `ext2`, `1024x768`/`1280x720` display modes, and kernel-backed Win32 Clipboard ([`docs/M54_USB_DISPLAY_CLIPBOARD_DESIGN.md`](M54_USB_DISPLAY_CLIPBOARD_DESIGN.md)). | **Complete** (`2cd7457`, PR #12) |
| **M55** | **Paragon File Explorer, Task Manager & `SHELL32.DLL`** | Source-informed `APEXEXP.EXE`, `APEXTMGR.EXE`, `SHELL32.DLL`, and kernel sysmon telemetry syscalls (`0x2020..0x2023`) with protected-PID (`0`/`4`) kill guards ([`docs/M55_EXPLORER_TASKMGR_DESIGN.md`](M55_EXPLORER_TASKMGR_DESIGN.md)). | **Complete** (`be433df`, PR #13) |
| **M56** | **Win NT Binary Compatibility & Crypto Wave** | Kernel ChaCha20 CSPRNG (`0x2024..0x2025`), `BCRYPT.DLL` (CSPRNG + FIPS 180-4 SHA-256), `CRYPT32.DLL`, `NTDLL.DLL`, and `ADVAPI32.DLL` ([`docs/M56_WINNT_COMPAT_WAVE_DESIGN.md`](M56_WINNT_COMPAT_WAVE_DESIGN.md)). | **Complete** (`0909ef8`, PR #14) |
| **M57** | **Browser Bring-Up (`APEXWEB.EXE` + UXP Staging)** | Native Ring 3 HTTP/1.1 + HTML/DOM browser (`APEXWEB.EXE`), `COPYING.MPL-2.0`, and Firefox/UXP staging & import audit tooling ([`docs/M57_BROWSER_BRINGUP_DESIGN.md`](M57_BROWSER_BRINGUP_DESIGN.md)). | **Complete** (`317df81`, PR #15) |
| **M58** | **Full Ring 3 `CMD.EXE` (CP/M–DOS Shell & NT CLI)** | Windows-familiar CP/M–DOS command processor, `.bat`/`.cmd` scripting, `>`/`>>` redirection, `%VAR%` expansion, `TASKLIST`, `TASKKILL`, `IPCONFIG`, and `APEXCTL` ([`docs/M58_CMD_DOS_SHELL_DESIGN.md`](M58_CMD_DOS_SHELL_DESIGN.md)). | **Complete** (`e70e759`, PR #16) |
| **M59** | **ATAPI CD-ROM & Read-Only ISO9660 (`D:\`)** | ATAPI PIO CD-ROM driver (`0x170`/`0x1F0`, SCSI `READ(12)`) and read-only ISO9660 filesystem mounted as `D:\` for both kernel and Ring 3 Win32 user space ([`docs/M59_ATAPI_CDROM_ISO9660_DESIGN.md`](M59_ATAPI_CDROM_ISO9660_DESIGN.md)). | **Complete** (`b59a2eb`, PR #17) |

## Completed Release Cycles: `v0.5.1.1` (`M60`–`M60.5`) & `v0.5.2` (`M61`–`M64`)

| Milestone | Scope | Key Deliverables & CI Qualification | Status |
| :--- | :--- | :--- | :--- |
| **M60** | **Dual Legacy BIOS + 64-bit UEFI Boot (Multiboot2 + GOP + OVMF)** | Multiboot2 (`0xE85250D6`) header + `4 GiB` early direct map (`boot64.S`), host-tested Multiboot2 tag parser (`base/boot/multiboot2.c`), UEFI GOP linear framebuffer (`drivers/video/gop_fb.c`), ACPI RSDP handoff (`drivers/acpi/acpi_pm.c`), `boot-info`, and live Dual BIOS + UEFI OVMF CI gate ([`docs/M60_UEFI_MULTIBOOT2_GOP_DESIGN.md`](M60_UEFI_MULTIBOOT2_GOP_DESIGN.md)). | **Complete** (`a89d2d4`, PR #19) |
| **M60.5** | **`v0.5.1.1` Release Hygiene, Unified Bundle & 11-DLL WO 5 ABI** | Single declarative staging manifest (`tools/release_payload_manifest.json`), WO 5 `*.exports.json` contracts for all 11 DLLs, verbatim SPDX `COPYING.MPL-2.0` + `COPYING.GPL-2.0`, and unified M52–M60 live QEMU smoke gate. | **Complete** (`2837773`, PR #20; `v0.5.1.1` at `769126c`, PR #21) |
| **M61** | **Unified Block/Volume Layer (`apex_blk` / `apex_vol`) & MBR/GPT Partitioning** | Uniform block-device vtable and volume registry; ATA PIO, ATAPI, and USB MSC migrated onto `apex_blk`; MBR/GPT + protective MBR + CRC32; Ring 3 `DISKPART.EXE` verified via `sgdisk --verify`, `fsck.fat -n -v`, and `e2fsck -fn`. | **Complete** (`6064096`, PR #22) |
| **M62** | **SATA / AHCI 1.3.1 Driver (`drivers/storage/ahci.c`)** | PCI MMIO AHCI controller discovery (`0x01:0x06:0x01`), HBA init, SATA/SATAPI port detection, FIS + Command List DMA, 48-bit LBA read/write/flush registered into `apex_blk`, qualified on QEMU `-machine q35` (`ich9-ahci`). | **Complete** (`873be94`, PR #23) |
| **M63** | **NVMe 1.4 Driver, ACPI `MCFG` / PCIe ECAM & MSI-X Affinity** | NVMe Admin + I/O queues over 64-bit BAR0, ACPI `MCFG` parsing, PCIe ECAM configuration space (`0xB0000000` on `q35`), and MSI-X interrupt affinity qualified on `-machine q35 -device nvme`. | **Complete** (`a992d9f`, PR #24) |
| **M64** | **Unified SCSI Core, `virtio-scsi` & UEFI OVMF GPT/ESP ISO-Detached Boot** | Shared `drivers/storage/scsi_core.c` for ATAPI/USB MSC/`virtio_scsi.c`, plus full ISO-detached 64-bit UEFI OVMF GPT/ESP install-and-boot on both AHCI and NVMe (`run_m64_uefi_gpt_qual.py`). | **Complete** (`9cb12ee`, PR #25; `05eddd4`, PR #26; `v0.5.2` at `01343cc`, PR #27) |

## Completed Release Cycle: `v0.5.3` NT Fundamentals Overhaul (`M65` – `M68`)

| Milestone | Scope | Key Deliverables & CI Qualification | Status |
| :--- | :--- | :--- | :--- |
| **M65** | **Memory Manager Overhaul (VAD, Heaps, Sections, 4-State PFN & Pool Tags)** | Per-process VAD table with 64 KiB null-guard, demand-zero `VirtualAlloc`, guard-page thread stacks, dynamic slab `Heap*`/`MSVCRT`, 4-state PFN + Commit Charge, kernel Section objects (shared + COW), 4-byte ASCII Pool Tags, `mm-stats`, `pool-tags`. | **Complete** (`2d8b5a2`, PR #28) |
| **M66** | **Executive Concurrency, Driver Primitives, Loader Hints & Kernel Modularization** | Ring 3 spin `CRITICAL_SECTION`, IOCP (`OVERLAPPED` bit-0 bypass), `ERESOURCE` lock hierarchy, RDTSC cycle accounting, WDM PDO→FDO lifecycle, 1s I/O timers, opt-in Kernel Verifier, `O(1)` PE64 export hint-index + `.local` probing, native socket handles, `exec-stats`, `locks`, `m66-selftest`. | **Complete** (`2636993`, PR #30) |
| **M67** | **`win32k` Scaling, Per-Thread Input Queues, GDI Batching & Shell Contracts** | 1,024-slot per-process Shadow GDI table, cross-process handle isolation, zero-copy DIBs, GDI batching, GIQ integer rasterizer, fixed-point ARGB compositing, per-thread input queues with key-up headroom, frosted hung windows, `SPI_SETWORKAREA`/`SHAppBarMessage`/Z-order bands/`RegisterShellHookWindow`, `LastKnownGood` rollback, `win32k-stats`, `m67-selftest`. | **Complete** (`ca43806`, PR #31) |
| **M68** | **Ring 3 Shell Decoupling (`WINLOGON.EXE` + `PRGNDESK.EXE`), Lucovsky SEH & OOP Crash Capture** | Ring 3 `WINLOGON.EXE` crash-only supervisor (clean exits stop, 2x respawn, >=3 -> `CMD.EXE` fallback, swappable `Shell=` + LKG rollback), decoupled `PRGNDESK.EXE` shell, 500-cycle WinSE soak, Lucovsky 1st/2nd-chance SEH, out-of-process `'MDMP'` 128 KiB crash capture, `winlogon-stats`, `m68-selftest`. | **Complete** (`444a572`, PR #32; `v0.5.3` at `832d217`, PR #33) |

## Post-`v0.5.3` Tracks (`v0.5.4+` & `v0.6.x`)

- **Modular Qt Desktop Shell (`PARAGONSHELL.EXE`, `v0.5.4+`):**
  - Build on M65–M68 foundations (`win32k.sys` as sole window manager/compositor, zero X11/Wayland/KWin/D-Bus, Ring 3 `WINLOGON.EXE` `Shell=` swap).
  - Single-process `PARAGONSHELL.EXE` hosting panels and `QPluginLoader` `.dll` widgets (clock, CPU/RAM monitor, network, USB eject, app launcher) styled with upstream Breeze `QStyle` and KF5 Tier 1 libraries over Qt `5.15.2`.
- **Paragon Browser Integration (`v0.5.4+` / `v0.5.5+`):**
  - Integrate the unbranded `MPL-2.0` UXP/Goanna Win64 browser build (`SEASONINREVERSES/paragon-browser` & `paragon-uxp`), progressively closing Win32/CRT/COM import gaps surfaced by `tools/apex_deps.py`.
- **Software OpenGL Fallback (`v0.5.6+`):**
  - Bring up Mesa Gallium `softpipe` proof-of-concept followed by `llvmpipe` software rendering for baseline OpenGL/WebGL compatibility on 2D framebuffers.
- **Hardware-Accelerated 3D Graphics (`v0.6.x+` — Strictly x86_64 Linux + KVM):**
  - Add `virtio-gpu-gl` 3D acceleration (Venus + Zink primary path, VirGL secondary path) strictly targeting **x86_64 Linux + KVM** QEMU hosts.
- **Additional Future Tracks:** Full `ext3` JBD journaling (writable `e2fsck`-verified `ext2` remains the supported root filesystem), `virtio-net` / gigabit NICs, NTFS read support, pure-C `mbedTLS` HTTPS in `APEXWEB.EXE`, full-duplex audio, and PE32-on-AMD64 (`W1`–`W4`) 32-bit compatibility ([`docs/PE32_ON_AMD64_COMPATIBILITY_PLAN.md`](PE32_ON_AMD64_COMPATIBILITY_PLAN.md)).
- **Out of Scope:** `exFAT` (shelved/removed at `d17fef7`), Android / Termux / mobile container host support or 3D acceleration, legacy parallel SCSI HBAs (LSI/Symbios/BusLogic), 32-bit `.sys` drivers, Linux driver shims, and unverified bare-metal hardware guarantees.
