# Paragon OS Documentation Index

Navigation guide for repository documentation in `docs/`, `third_party/`, and the repository root, organized into **current guides (`v0.5.3`)**, **publication records**, **qualification evidence & contracts**, **milestone design specs (`M46`–`M60`)**, and **historical snapshots**.

## 1. Current Guides (Start Here)
- **[`PARAGON_OS_MANUAL.md`](PARAGON_OS_MANUAL.md)** — **Operating & Developer Manual (`v0.5.3`)**: projected bare-metal & QEMU VM system requirements, Dual BIOS/UEFI boot, `DISKPART.EXE`, File Explorer (`APEXEXP.EXE`), Task Manager (`APEXTMGR.EXE`), `CMD.EXE` & kernel shell, M65–M68 diagnostics (`mm-stats`, `pool-tags`, `exec-stats`, `locks`, `win32k-stats`, `winlogon-stats`), networking & `APEXWEB.EXE`, testing/debugging native Windows NT PE64 binaries, and QEMU troubleshooting.
- [`../README.md`](../README.md) — Project overview, `v0.5.3` capabilities, support matrix, GNU Make `4.3+` build prerequisites, and quick commands.
- [`QUICKSTART.md`](QUICKSTART.md) — Download, verify, boot, and run the QEMU VM bundle (`v0.5.3`), plus ISO preview vs. VM disk installation guidance.
- [`TROUBLESHOOTING.md`](TROUBLESHOOTING.md) — QEMU setup fixes, disk backup/reset procedures, serial logs, and display/storage diagnostics (`v0.5.3`).
- [`ARCHITECTURE.md`](ARCHITECTURE.md) — High-level AMD64 kernel, M65–M68 NT fundamentals, PE32+ subsystem (`11` DLLs / `782` exports), `apex_blk` storage (AHCI/NVMe/VirtIO-SCSI/FAT32/ext2/ISO9660), `virtio-gpu` 2D / UEFI GOP / BGA display, and Dual BIOS/UEFI boot overview.
- [`STATUS.md`](STATUS.md) — Component maturity and qualification matrix (`v0.5.3` published, `28/28` CI gates green).
- [`ROADMAP.md`](ROADMAP.md) — Completed `v0.5.1`–`v0.5.3` (`M51`–`M68`) and post-`v0.5.3` roadmap (`PARAGONSHELL.EXE`, Paragon Browser, software OpenGL, x86_64-only `virtio-gpu-gl` 3D).

## 2. Publication Records & Release Management
- **[Published `v0.5.3` GitHub Release](https://github.com/SEASONINREVERSES/paragon-os/releases/tag/v0.5.3)** & **[`RELEASE_NOTES_v0.5.3.md`](RELEASE_NOTES_v0.5.3.md)** — `v0.5.3` NT Fundamentals Overhaul (`M65`–`M68`, `28/28` CI gates green).
- **[Published `v0.5.2` GitHub Release](https://github.com/SEASONINREVERSES/paragon-os/releases/tag/v0.5.2)** & [`RELEASE_NOTES_v0.5.2.md`](RELEASE_NOTES_v0.5.2.md) — `v0.5.2` Storage, Volume Management & UEFI GPT Overhaul (`M61`–`M64`).
- [`RELEASE_NOTES_v0.5.1.1.md`](RELEASE_NOTES_v0.5.1.1.md) — `v0.5.1.1` Unified `512 MiB` Bundle, 11-DLL WO 5 ABI & Dual BIOS/UEFI Boot (`M60`–`M60.5`).
- [`RELEASE_NOTES_v0.5.1.md`](RELEASE_NOTES_v0.5.1.md) — `v0.5.1` release notes (`M51`–`M59`).
- **[Published `v0.5.0` GitHub Release](https://github.com/SEASONINREVERSES/paragon-os/releases/tag/v0.5.0)** & [`RELEASE_NOTES_v0.5.0.md`](RELEASE_NOTES_v0.5.0.md) — `v0.5.0` (`M45`–`M50`) publication record.
- **[Published `v0.4.5` GitHub Release](https://github.com/SEASONINREVERSES/paragon-os/releases/tag/v0.4.5)** — Earlier `v0.4.5` Developer Preview publication record.
- [`RELEASE_PROCESS.md`](RELEASE_PROCESS.md) — RC qualification, immutable-bundle, M30+WO 6, pre/post hash, and re-download parity publication policy.
- [`../CHANGELOG.md`](../CHANGELOG.md) — Chronological changelog (`v0.5.3` back to `v0.4.0` and historical entries).
- [`CREDITS.md`](CREDITS.md) — Upstream component attributions and license acknowledgments.
- [`../THIRD_PARTY_LICENSES.md`](../THIRD_PARTY_LICENSES.md) — Pinned upstream source commits, SHA-256 digests, and full third-party license texts.

## 3. Qualification Evidence, Policies & Contracts
- [`CI_POLICY.md`](CI_POLICY.md) — Multi-tier CI architecture (`28` automated CI gates + Nightly + RC), WO 5 ABI enforcement, i386 Option 2 opt-ins, and qualification matrix.
- [`QUALIFICATION_PROFILES.md`](QUALIFICATION_PROFILES.md) — Host/container toolchains and QEMU qualification profiles (`-machine pc` BIOS & `-machine q35` UEFI OVMF).
- [`WO6_LIFECYCLE_CONTRACT.md`](WO6_LIFECYCLE_CONTRACT.md) — AMD64 Ring 3 lifecycle, fault-containment, zero-leak teardown, and same-boot post-fault desktop contract.
- [`WO8_PE_QT_QUALIFICATION_CONTRACT.md`](WO8_PE_QT_QUALIFICATION_CONTRACT.md) — Windows x64/MinGW-w64 PE Qt qualification contract and failure taxonomy.
- [`REUSE_POLICY.md`](REUSE_POLICY.md) — ReactOS-first provenance procedure, source separation, and MIT ↔ GPL/LGPL/MPL matrix.
- [`UPSTREAM_INVENTORY.md`](UPSTREAM_INVENTORY.md) — Reconciled upstream inventory & provenance tracking.
- [`../third_party/UPSTREAM_MANIFEST.json`](../third_party/UPSTREAM_MANIFEST.json) — Machine-verified upstream manifest checked by `tools/verify_m31_reuse_controls.py`.
- [`I386_FREEZE_BASELINE.md`](I386_FREEZE_BASELINE.md) & [`I386_SHARED_CODE_AUDIT.md`](I386_SHARED_CODE_AUDIT.md) — Frozen standalone i386 baseline (`i386-freeze-v0.2.38c`, `42b154e`) and shared-code audit.
- [`PE32_ON_AMD64_COMPATIBILITY_PLAN.md`](PE32_ON_AMD64_COMPATIBILITY_PLAN.md) — Future engineering plan for 32-bit Windows PE32 compatibility on AMD64.

## 4. `v0.5.1.1` (`M60`) & `v0.5.1` (`M51`–`M59`) Design Specs
- [`M60_UEFI_MULTIBOOT2_GOP_DESIGN.md`](M60_UEFI_MULTIBOOT2_GOP_DESIGN.md) — Dual Legacy BIOS + UEFI Boot (Multiboot2, 4 GiB Early Map, UEFI GOP, ACPI RSDP & OVMF CI) (`a89d2d4`).
- [`M51_INTEGRATED_RUNTIME_DESIGN.md`](M51_INTEGRATED_RUNTIME_DESIGN.md) — `512 MiB` integrated Qt `5.15.2` + Wine `10.0` + Tier 2 runtime & `LGPL-3.0` compliance (`b607792`).
- [`M52_DEBUG_LFN_DESIGN.md`](M52_DEBUG_LFN_DESIGN.md) — Win NT Debugging Suite (`apex_deps.py`, `[DBG_LOAD]`, `[STUB_HIT]`, `.pdata` crash dumper) & Writable VFAT LFN (`5f15289`).
- [`M53_LIVE_INTERNET_DESIGN.md`](M53_LIVE_INTERNET_DESIGN.md) — Live SLIRP Internet connectivity (RTL8139, DHCPv4, ARP, DNS, TCP/UDP) & Ring 3 `WS2_32.DLL` / `IPHLPAPI.DLL` (`2ed86c4`).
- [`M54_USB_DISPLAY_CLIPBOARD_DESIGN.md`](M54_USB_DISPLAY_CLIPBOARD_DESIGN.md) — USB xHCI 1.1 / HID / Mass Storage (FAT32 LFN & `ext2`), `1024x768` & `1280x720` display modes, and Win32 Clipboard (`2cd7457`).
- [`M55_EXPLORER_TASKMGR_DESIGN.md`](M55_EXPLORER_TASKMGR_DESIGN.md) — Source-informed File Explorer (`APEXEXP.EXE`), Task Manager (`APEXTMGR.EXE`), `SHELL32.DLL`, and kernel sysmon syscalls (`be433df`).
- [`M56_WINNT_COMPAT_WAVE_DESIGN.md`](M56_WINNT_COMPAT_WAVE_DESIGN.md) — Kernel ChaCha20 CSPRNG, `BCRYPT.DLL`, `CRYPT32.DLL`, `NTDLL.DLL`, and `ADVAPI32.DLL` (`0909ef8`).
- [`M57_BROWSER_BRINGUP_DESIGN.md`](M57_BROWSER_BRINGUP_DESIGN.md) — Stepping-stone HTTP/HTML browser (`APEXWEB.EXE`), `COPYING.MPL-2.0`, and Firefox/UXP staging (`317df81`).
- [`M58_CMD_DOS_SHELL_DESIGN.md`](M58_CMD_DOS_SHELL_DESIGN.md) — Full Ring 3 `CMD.EXE` (CP/M–DOS shell, `.bat` engine, redirection, `TASKLIST`, `TASKKILL`, `IPCONFIG`, `APEXCTL`) (`e70e759`).
- [`M59_ATAPI_CDROM_ISO9660_DESIGN.md`](M59_ATAPI_CDROM_ISO9660_DESIGN.md) — ATAPI CD-ROM PIO driver & read-only ISO9660 (`D:\`) for kernel and Ring 3 user space (`b59a2eb`).

## 5. `v0.5.0` (`M46`–`M50`) Design Specs
- [`M46_VIRTIO_GPU_2D_DESIGN.md`](M46_VIRTIO_GPU_2D_DESIGN.md) — PCI `virtio-gpu` 2D driver & BGA fallback (`b7cbc9b`).
- [`M47_PE64_LOADER_STORAGE_DESIGN.md`](M47_PE64_LOADER_STORAGE_DESIGN.md) — PE64 streaming loader, VMM, VFAT LFN, TLS & unwind (`1ac2157`).
- [`M48_WINE_PE64_DESIGN.md`](M48_WINE_PE64_DESIGN.md) & [`M48_NAMESPACE_BOUNDARY.md`](M48_NAMESPACE_BOUNDARY.md) — Upstream Wine `10.0` PE64 DLL integration & namespace boundary (`988c4b9`).
- [`M49_PE_QT_CLOSURE_DESIGN.md`](M49_PE_QT_CLOSURE_DESIGN.md) — Upstream ICU-free PE64 Qt `5.15.2` closure & Tier 2 DLLs (`eef1ce4`).
- [`M50_PROMOTION_CHECKLIST.md`](M50_PROMOTION_CHECKLIST.md) — `v0.5.0` exact-bundle qualification gate checklist & licensing audit.

## 6. Historical Snapshots & Milestone Records (`M1`–`M44`)
*Note: The documents below are preserved point-in-time snapshots. For current status and publication records, use Sections 1–4 above.*

- [`HISTORY.md`](HISTORY.md) — Historical milestone progression (`M1`–`M68`), published releases (`v0.4.0`–`v0.5.3`), and frozen `i386` baseline records.
- **Pre-`v0.5.0` Release Snapshots:** [`M44_CAPABILITY_MATRIX.md`](M44_CAPABILITY_MATRIX.md), [`M44_RELEASE_CLOSEOUT_REPORT.md`](M44_RELEASE_CLOSEOUT_REPORT.md), [`RELEASE_NOTES_v0.4.5.md`](RELEASE_NOTES_v0.4.5.md), [`RELEASE_NOTES_v0.4.1.md`](RELEASE_NOTES_v0.4.1.md), [`RELEASE_NOTES_v0.4.0.md`](RELEASE_NOTES_v0.4.0.md), [`RELEASE_CHECKLIST_v0.4.0.md`](RELEASE_CHECKLIST_v0.4.0.md).
- **`M31`–`M43` Reports:** [`INFRA_INVENTORY_M31.md`](INFRA_INVENTORY_M31.md), [`M31_BASELINE_REPORT.md`](M31_BASELINE_REPORT.md), [`M32_DRIVER_FOUNDATION_DESIGN.md`](M32_DRIVER_FOUNDATION_DESIGN.md) / [`M32_MILESTONE_REPORT.md`](M32_MILESTONE_REPORT.md), [`M33_GDI_USER_DESIGN.md`](M33_GDI_USER_DESIGN.md) / [`M33_MILESTONE_REPORT.md`](M33_MILESTONE_REPORT.md), [`M34_STORAGE_EXT2_DESIGN.md`](M34_STORAGE_EXT2_DESIGN.md) / [`M34_MILESTONE_REPORT.md`](M34_MILESTONE_REPORT.md), [`M35_RUNTIME_LOADER_CFG_DESIGN.md`](M35_RUNTIME_LOADER_CFG_DESIGN.md) / [`M35_MILESTONE_REPORT.md`](M35_MILESTONE_REPORT.md), [`M36_NETWORK_SOCKETS_DESIGN.md`](M36_NETWORK_SOCKETS_DESIGN.md) / [`M36_MILESTONE_REPORT.md`](M36_MILESTONE_REPORT.md), [`M37_AUDIO_FULL_DUPLEX_DESIGN.md`](M37_AUDIO_FULL_DUPLEX_DESIGN.md) / [`M37_MILESTONE_REPORT.md`](M37_MILESTONE_REPORT.md), [`M38_WINE_DLL_DESIGN.md`](M38_WINE_DLL_DESIGN.md) / [`M38_MILESTONE_REPORT.md`](M38_MILESTONE_REPORT.md), [`M39_QT_QUALIFICATION_DESIGN.md`](M39_QT_QUALIFICATION_DESIGN.md) / [`M39_MILESTONE_REPORT.md`](M39_MILESTONE_REPORT.md), [`M40_EXFAT_DESIGN.md`](M40_EXFAT_DESIGN.md) / [`M40_MILESTONE_REPORT.md`](M40_MILESTONE_REPORT.md), [`M41_INSTALLER_DESIGN.md`](M41_INSTALLER_DESIGN.md) / [`M41_MILESTONE_REPORT.md`](M41_MILESTONE_REPORT.md), [`M42_GUI_INSTALLER_DESIGN.md`](M42_GUI_INSTALLER_DESIGN.md) / [`M42_MILESTONE_REPORT.md`](M42_MILESTONE_REPORT.md), [`M43_HARDENING_PROVENANCE_REPORT.md`](M43_HARDENING_PROVENANCE_REPORT.md).
- **`M1`–`M29` Subsystem Policies:** [`RELEASE_HARDENING_M29_POLICY.md`](RELEASE_HARDENING_M29_POLICY.md), [`DESKTOP_EXTERNAL_APP_M28_POLICY.md`](DESKTOP_EXTERNAL_APP_M28_POLICY.md), [`THIRD_PARTY_UTILITIES_M27_POLICY.md`](THIRD_PARTY_UTILITIES_M27_POLICY.md), [`GUI_BITMAP_CONTROLS_POLICY.md`](GUI_BITMAP_CONTROLS_POLICY.md), [`FILESYSTEM_NAMESPACE_POLICY.md`](FILESYSTEM_NAMESPACE_POLICY.md), [`SYNC_AND_CONSOLE_REDIR_POLICY.md`](SYNC_AND_CONSOLE_REDIR_POLICY.md), [`GUI_INPUT_ROUTING_POLICY.md`](GUI_INPUT_ROUTING_POLICY.md), [`INTEGRATED_WORKFLOW_POLICY.md`](INTEGRATED_WORKFLOW_POLICY.md), [`GUI_AND_QMP_POLICY.md`](GUI_AND_QMP_POLICY.md), [`PROCESS_AND_PIPE_POLICY.md`](PROCESS_AND_PIPE_POLICY.md), [`WRITABLE_FAT32_POLICY.md`](WRITABLE_FAT32_POLICY.md), [`CONCURRENCY_AND_LOADER_LIFETIME_POLICY.md`](CONCURRENCY_AND_LOADER_LIFETIME_POLICY.md), [`DYNAMIC_MEMORY_AND_LOADER_POLICY.md`](DYNAMIC_MEMORY_AND_LOADER_POLICY.md), [`PREEMPTION_AND_SYNCHRONIZATION_POLICY.md`](PREEMPTION_AND_SYNCHRONIZATION_POLICY.md), [`FILE_INPUT_AND_CRT_POLICY.md`](FILE_INPUT_AND_CRT_POLICY.md), [`EXTERNAL_COMPATIBILITY_TARGET.md`](EXTERNAL_COMPATIBILITY_TARGET.md), [`THIRD_PARTY_UTILITY_COMPAT.md`](THIRD_PARTY_UTILITY_COMPAT.md), [`LDR_DEPENDENCY_POLICY.md`](LDR_DEPENDENCY_POLICY.md), [`I386_MEMORY_PROTECTION_POLICY.md`](I386_MEMORY_PROTECTION_POLICY.md), [`ROADMAP_M18_M21.md`](ROADMAP_M18_M21.md).
