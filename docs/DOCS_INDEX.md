# Apex OS / Ape X Documentation Index

Navigation guide for repository documentation in `docs/`, `third_party/`, and the repository root, separated into **current guides**, **publication records**, **qualification evidence & contracts**, **post-M45 roadmap & design specs**, and **historical snapshots**.

## 1. Current Guides (Start Here)
- [`../README.md`](../README.md) — Project overview, published `v0.4.5` / merged M45 / unreleased M46 status boundary, GNU Make `4.3+` build prerequisite, and quick commands.
- [`QUICKSTART.md`](QUICKSTART.md) — Download, verify, boot, and run the published **`v0.4.5`** VM bundle (**APEX DOC STUDIO**), plus ISO preview vs. disposable VM disk installation guidance.
- [`TROUBLESHOOTING.md`](TROUBLESHOOTING.md) — QEMU setup fixes, backup & target-disk identification before reset, serial logs, known `v0.4.5` limitations, and unreleased M46 display diagnostics.
- [`ARCHITECTURE.md`](ARCHITECTURE.md) — High-level AMD64 kernel (`2 MiB` pool), PE32+ subsystem, FAT32/ext2 storage, BGA display (+ unreleased M46 `virtio-gpu` 2D), and boot mode overview.
- [`STATUS.md`](STATUS.md) — Component maturity matrix separating published `v0.4.5`, merged M45 (`104667f`), unreleased M46 (PR #2), and deferred `v0.5.0`.

## 2. Final Publication Record & Release Management
- **[Published `v0.4.5` GitHub Release (Latest Pre-Release)](https://github.com/SEASONINREVERSES/apex-os/releases/tag/v0.4.5)** — Authoritative final publication record (`2026-12-14T08:21:33Z`, annotated tag `02783a7` → `60093b9`, 13 assets incl. GPL corresponding source; shipped binaries from `3f562b1` / RC Run #5).
- [`RELEASE_PROCESS.md`](RELEASE_PROCESS.md) — Current RC qualification, immutable-bundle, M30+WO 6, pre/post hash, and re-download parity publication policy (`v0.4.0` publisher script marked historical).
- [`../CHANGELOG.md`](../CHANGELOG.md) — Chronological changelog (published `v0.4.5`, merged M45, unreleased M46, plus preserved historical entries).
- [`CREDITS.md`](CREDITS.md) — Upstream component attributions and deferred Qt/KDE acknowledgment (not a license-compliance substitute).
- [`../THIRD_PARTY_LICENSES.md`](../THIRD_PARTY_LICENSES.md) — Pinned upstream source commits, SHA-256 digests, and full third-party license texts.

## 3. Qualification Evidence, Policies & Contracts
- [`CI_POLICY.md`](CI_POLICY.md) — Multi-tier CI architecture (`ci.yml`, `nightly.yml`, `release-candidate.yml`, M45 workflows, unreleased `m46-virtio-gpu.yml`), WO 5 ABI enforcement vs. printed totals, i386 Option 2 opt-ins, M46 evidence matrix, and preserved historical M44 ledger.
- [`QUALIFICATION_PROFILES.md`](QUALIFICATION_PROFILES.md) — Host/container toolchains, published `v0.4.5` QEMU profiles (ISO-detached `ext2`, isolated-peer RTL8139, playback-only AC'97), and unreleased M46 display profiles.
- [`WO6_LIFECYCLE_CONTRACT.md`](WO6_LIFECYCLE_CONTRACT.md) — AMD64 Ring 3 lifecycle, fault-containment, disposable `\QUAL\` staging, untouched `\APEX\`, and same-boot post-fault desktop contract (with BGA vs. `virtio-gpu` evidence separation).
- [`WO8_PE_QT_QUALIFICATION_CONTRACT.md`](WO8_PE_QT_QUALIFICATION_CONTRACT.md) — Windows x64/MinGW-w64 PE Qt qualification contract, 4-stage failure taxonomy, strict `\QUAL\` staging boundary, and scoped M45 WO 8 results (`49541592242`).
- [`REUSE_POLICY.md`](REUSE_POLICY.md) — 8-step ReactOS-first procedure (`9425bc517909906e8299c99653e2558c618a48bd`), 4 reuse decisions, source separation, MIT ↔ GPL/LGPL matrix, and 7-row shared-interface template.
- [`UPSTREAM_INVENTORY.md`](UPSTREAM_INVENTORY.md) — Reconciled upstream inventory & provenance tracking.
- [`../third_party/UPSTREAM_MANIFEST.json`](../third_party/UPSTREAM_MANIFEST.json) — Machine-verified upstream manifest checked by `tools/verify_m31_reuse_controls.py`.
- [`I386_FREEZE_BASELINE.md`](I386_FREEZE_BASELINE.md) — Frozen standalone i386 baseline (`i386-freeze-v0.2.38c`, `42b154e`), preservation export, and manual reproduction.
- [`I386_SHARED_CODE_AUDIT.md`](I386_SHARED_CODE_AUDIT.md) — Classification of i386-only, shared, host-test, and PE32-reusable source files.
- [`PE32_ON_AMD64_COMPATIBILITY_PLAN.md`](PE32_ON_AMD64_COMPATIBILITY_PLAN.md) — Post-`v0.4.x` engineering plan for future 32-bit Windows PE32 compatibility on AMD64.

## 4. Roadmap & Post-M45 Design Specs
- [`HISTORY.md`](HISTORY.md) — Historical milestone progression (`M1`–`M50`), earlier published baselines (`v0.4.0`–`v0.4.5`), and frozen `i386` records
- [`ROADMAP.md`](ROADMAP.md) — Verified `M1`–`M45` history, authorized `M46`–`M50` (`v0.5.0`) plan, M48 Stop/Go gate, and owner Qt-gate boundary.
- [`M46_VIRTIO_GPU_2D_DESIGN.md` *(on open PR #2 / `m46-virtio-gpu-2d`)*](https://github.com/SEASONINREVERSES/apex-os/blob/f76d8116f9626c54a03df77376d478ee896795dd/docs/M46_VIRTIO_GPU_2D_DESIGN.md) — M46 PCI `virtio-gpu` 2D & BGA fallback design contract.
- [`M47_PE64_LOADER_STORAGE_DESIGN.md` *(on open PR #2 / `m46-virtio-gpu-2d`)*](https://github.com/SEASONINREVERSES/apex-os/blob/f76d8116f9626c54a03df77376d478ee896795dd/docs/M47_PE64_LOADER_STORAGE_DESIGN.md) — M47 PE64 loader, page-backed VMM & read-only FAT32 LFN design spec (next / not started).
- [`M48_WINE_PE64_DESIGN.md` *(on open PR #2 / `m46-virtio-gpu-2d`)*](https://github.com/SEASONINREVERSES/apex-os/blob/f76d8116f9626c54a03df77376d478ee896795dd/docs/M48_WINE_PE64_DESIGN.md) — M48 upstream Wine PE64 DLL integration & `LGPL-2.1-or-later` license audit spec (planned; mandatory Stop/Go).

## 5. Historical Snapshots & Milestone Records (`M1`–`M44`)
*Note: The documents below are preserved point-in-time snapshots. For current status and publication records, use Sections 1–3 above.*

### `v0.4.5` (M44) Pre-Publication Closeout Snapshots
- [`M44_CAPABILITY_MATRIX.md`](M44_CAPABILITY_MATRIX.md) — M44 (`v0.4.5`) capability matrix (7-objective assessment + 14-area breakdown).
- [`M44_RELEASE_CLOSEOUT_REPORT.md`](M44_RELEASE_CLOSEOUT_REPORT.md) — Historical pre-publication M44 closeout snapshot (`3f562b1` RC Run #5 & CI Run #142; see [Published `v0.4.5` Release](https://github.com/SEASONINREVERSES/apex-os/releases/tag/v0.4.5) for final publication).
- [`RELEASE_NOTES_v0.4.5.md`](RELEASE_NOTES_v0.4.5.md) — Historical pre-publication `v0.4.5` release notes snapshot (superseded as publication record by [Release `v0.4.5`](https://github.com/SEASONINREVERSES/apex-os/releases/tag/v0.4.5)).

### Historical `v0.4.0` / `v0.4.1` Release Records
- [`RELEASE_NOTES_v0.4.1.md`](RELEASE_NOTES_v0.4.1.md) — Published `v0.4.1` (M30.1) GitHub pre-release notes (`8853b08`, Run #94, `2026-12-06`).
- [`RELEASE_NOTES_v0.4.0.md`](RELEASE_NOTES_v0.4.0.md) — Published `v0.4.0` (M30) GitHub pre-release notes (`ebf019b`, `2026-12-06`; flicker-fix candidate `26a8cb7`, Run #93).
- [`RELEASE_CHECKLIST_v0.4.0.md`](RELEASE_CHECKLIST_v0.4.0.md) — Milestone 30 qualification matrix (`M30-T01`–`M30-T14`).

### Historical `M31`–`M43` Design & Milestone Reports
- [`INFRA_INVENTORY_M31.md`](INFRA_INVENTORY_M31.md) — M31.3 9-area kernel/driver infrastructure baseline audit.
- [`M31_BASELINE_REPORT.md`](M31_BASELINE_REPORT.md) — M31 baseline & exit report (`066c02f`, Run #97).
- [`M32_DRIVER_FOUNDATION_DESIGN.md`](M32_DRIVER_FOUNDATION_DESIGN.md) / [`M32_MILESTONE_REPORT.md`](M32_MILESTONE_REPORT.md) — M32 driver foundation & ReactOS `null.c` proof port.
- [`M33_GDI_USER_DESIGN.md`](M33_GDI_USER_DESIGN.md) / [`M33_MILESTONE_REPORT.md`](M33_MILESTONE_REPORT.md) — M33 GDI/USER & software display stack.
- [`M34_STORAGE_EXT2_DESIGN.md`](M34_STORAGE_EXT2_DESIGN.md) / [`M34_MILESTONE_REPORT.md`](M34_MILESTONE_REPORT.md) — M34 storage & writable `ext2` (`> 4 GiB` host fixture).
- [`M35_RUNTIME_LOADER_CFG_DESIGN.md`](M35_RUNTIME_LOADER_CFG_DESIGN.md) / [`M35_MILESTONE_REPORT.md`](M35_MILESTONE_REPORT.md) — M35 runtime, loader & configuration contracts.
- [`M36_NETWORK_SOCKETS_DESIGN.md`](M36_NETWORK_SOCKETS_DESIGN.md) / [`M36_MILESTONE_REPORT.md`](M36_MILESTONE_REPORT.md) — M36 network driver & sockets design/report.
- [`M37_AUDIO_FULL_DUPLEX_DESIGN.md`](M37_AUDIO_FULL_DUPLEX_DESIGN.md) / [`M37_MILESTONE_REPORT.md`](M37_MILESTONE_REPORT.md) — M37 AC'97 audio & PCM mixer *(playback-only qualified in M44-09; capture deferred)*.
- [`M38_WINE_DLL_DESIGN.md`](M38_WINE_DLL_DESIGN.md) / [`M38_MILESTONE_REPORT.md`](M38_MILESTONE_REPORT.md) — *(Historical archive — internal Apex-native prototype; upstream Wine deferred to M48)*.
- [`M39_QT_QUALIFICATION_DESIGN.md`](M39_QT_QUALIFICATION_DESIGN.md) / [`M39_MILESTONE_REPORT.md`](M39_MILESTONE_REPORT.md) — *(Historical archive — frozen internal Apex-native prototype; upstream Qt deferred to M49)*.
- [`M40_EXFAT_DESIGN.md`](M40_EXFAT_DESIGN.md) / [`M40_MILESTONE_REPORT.md`](M40_MILESTONE_REPORT.md) — *(Historical archive — exFAT shelved/removed `2026-12-13` UTC)*.
- [`M41_INSTALLER_DESIGN.md`](M41_INSTALLER_DESIGN.md) / [`M41_MILESTONE_REPORT.md`](M41_MILESTONE_REPORT.md) — M41 installation engine & official `Ape X` logo asset.
- [`M42_GUI_INSTALLER_DESIGN.md`](M42_GUI_INSTALLER_DESIGN.md) / [`M42_MILESTONE_REPORT.md`](M42_MILESTONE_REPORT.md) — M42 graphical installer wizard.
- [`M43_HARDENING_PROVENANCE_REPORT.md`](M43_HARDENING_PROVENANCE_REPORT.md) — Historical M43 hardening & provenance report.

### Historical `M1`–`M29` Subsystem Policies
- [`RELEASE_HARDENING_M29_POLICY.md`](RELEASE_HARDENING_M29_POLICY.md), [`DESKTOP_EXTERNAL_APP_M28_POLICY.md`](DESKTOP_EXTERNAL_APP_M28_POLICY.md), [`THIRD_PARTY_UTILITIES_M27_POLICY.md`](THIRD_PARTY_UTILITIES_M27_POLICY.md), [`GUI_BITMAP_CONTROLS_POLICY.md`](GUI_BITMAP_CONTROLS_POLICY.md), [`FILESYSTEM_NAMESPACE_POLICY.md`](FILESYSTEM_NAMESPACE_POLICY.md), [`SYNC_AND_CONSOLE_REDIR_POLICY.md`](SYNC_AND_CONSOLE_REDIR_POLICY.md), [`GUI_INPUT_ROUTING_POLICY.md`](GUI_INPUT_ROUTING_POLICY.md), [`INTEGRATED_WORKFLOW_POLICY.md`](INTEGRATED_WORKFLOW_POLICY.md), [`GUI_AND_QMP_POLICY.md`](GUI_AND_QMP_POLICY.md), [`PROCESS_AND_PIPE_POLICY.md`](PROCESS_AND_PIPE_POLICY.md), [`WRITABLE_FAT32_POLICY.md`](WRITABLE_FAT32_POLICY.md), [`CONCURRENCY_AND_LOADER_LIFETIME_POLICY.md`](CONCURRENCY_AND_LOADER_LIFETIME_POLICY.md), [`DYNAMIC_MEMORY_AND_LOADER_POLICY.md`](DYNAMIC_MEMORY_AND_LOADER_POLICY.md), [`PREEMPTION_AND_SYNCHRONIZATION_POLICY.md`](PREEMPTION_AND_SYNCHRONIZATION_POLICY.md), [`FILE_INPUT_AND_CRT_POLICY.md`](FILE_INPUT_AND_CRT_POLICY.md), [`EXTERNAL_COMPATIBILITY_TARGET.md`](EXTERNAL_COMPATIBILITY_TARGET.md), [`THIRD_PARTY_UTILITY_COMPAT.md`](THIRD_PARTY_UTILITY_COMPAT.md), [`LDR_DEPENDENCY_POLICY.md`](LDR_DEPENDENCY_POLICY.md), [`I386_MEMORY_PROTECTION_POLICY.md`](I386_MEMORY_PROTECTION_POLICY.md), [`ROADMAP_M18_M21.md`](ROADMAP_M18_M21.md).

## M46–M50 (`v0.5.0`) Design Specs & Promotion Readiness

- [`docs/M46_VIRTIO_GPU_2D_DESIGN.md`](M46_VIRTIO_GPU_2D_DESIGN.md) — M46 PCI `virtio-gpu` 2D driver & BGA fallback design spec (merged at `b7cbc9b`)
- [`docs/M47_PE64_LOADER_STORAGE_DESIGN.md`](M47_PE64_LOADER_STORAGE_DESIGN.md) — M47 PE64 streaming loader, VMM, VFAT LFN, TLS & unwind design spec (merged at `1ac2157`)
- [`docs/M48_WINE_PE64_DESIGN.md`](M48_WINE_PE64_DESIGN.md) — M48 upstream Wine `10.0` PE64 DLL integration & `LGPL-2.1` provenance spec (merged at `988c4b9`)
- [`docs/M48_NAMESPACE_BOUNDARY.md`](M48_NAMESPACE_BOUNDARY.md) — Frozen Apex Core vs. Wine `10.0` DLL namespace ownership boundary
- [`docs/M49_PE_QT_CLOSURE_DESIGN.md`](M49_PE_QT_CLOSURE_DESIGN.md) — M49 upstream ICU-free PE64 Qt `5.15.2` closure & Tier 2 DLL design spec (merged at `eef1ce4`)
- [`docs/M50_PROMOTION_CHECKLIST.md`](M50_PROMOTION_CHECKLIST.md) — M50 / `v0.5.0` pre-promotion gate checklist, licensing audit, and owner sign-off steps
- [`docs/RELEASE_NOTES_v0.5.0.md`](RELEASE_NOTES_v0.5.0.md) — Pre-promotion draft release notes for `v0.5.0` (`VERSION=0.4.5` held)

## `v0.5.1` (`M51`–`M57`) & `v0.5.2` Design Specs

- [`docs/M51_INTEGRATED_RUNTIME_DESIGN.md`](M51_INTEGRATED_RUNTIME_DESIGN.md) *(merged at `b607792`)*
- [`docs/M52_DEBUG_LFN_DESIGN.md`](M52_DEBUG_LFN_DESIGN.md) — M52 Win NT Debugging Suite (`apex-deps`, `[DBG_LOAD]`, `[STUB_HIT]`, `.pdata` crash stack-trace dumper) & Writable VFAT LFN design spec
- `docs/M53_LIVE_INTERNET_DESIGN.md` — Milestone 53 live internet connectivity, kernel socket syscalls, and Ring 3 `WS2_32.DLL` / `IPHLPAPI.DLL` design
- [`docs/ROADMAP.md`](ROADMAP.md) — Active `v0.5.1` (`M51`–`M57`: Integrated Runtime, Debugging Suite, Internet Connectivity, USB xHCI/HID/MSC, Explorer & Task Manager, NT Binary Wave, Browser) and `v0.5.2` (Dual Legacy BIOS + UEFI Boot) roadmap
- [`M54_USB_DISPLAY_CLIPBOARD_DESIGN.md`](M54_USB_DISPLAY_CLIPBOARD_DESIGN.md) — Milestone 54 USB xHCI/HID/Mass Storage (FAT32 LFN & ext2), 1024x768/1280x720 Display Modes, and Win32 Clipboard design.
- [M55_EXPLORER_TASKMGR_DESIGN.md](M55_EXPLORER_TASKMGR_DESIGN.md) — Milestone 55 source-informed File Explorer (APEXEXP.EXE), Task Manager (APEXTMGR.EXE), SHELL32.DLL, and kernel telemetry syscalls
- `docs/M56_WINNT_COMPAT_WAVE_DESIGN.md` — M56 Win NT Binary Compatibility Wave (CSPRNG, BCRYPT, CRYPT32, NTDLL, ADVAPI32)
- `docs/M57_BROWSER_BRINGUP_DESIGN.md` — M57 Browser Bring-Up (Stepping-Stone HTTP/HTML Browser & MPL-2.0 Firefox/UXP Staging)
- `docs/M58_CMD_DOS_SHELL_DESIGN.md` — M58 Full Ring 3 CMD.EXE (CP/M-DOS Shell, Batch Engine & NT CLI Tools)
- `docs/M59_ATAPI_CDROM_ISO9660_DESIGN.md` — M59 ATAPI CD-ROM Driver & Read-Only ISO9660 (`D:\`) Design
