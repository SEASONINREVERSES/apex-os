# Apex OS / Ape X Documentation Index

Navigation guide for all project documentation in `docs/`, `third_party/`, and the repository root.

## Start Here (`v0.4.1` Verified Developer Preview)
- [`../README.md`](../README.md) — Project overview, verified baselines, `0.5.0` roadmap summary, quick build & boot commands.
- [`QUICKSTART.md`](QUICKSTART.md) — Download, verify, boot, and run **APEX DOC STUDIO** end-to-end.
- [`ARCHITECTURE.md`](ARCHITECTURE.md) — High-level AMD64 kernel, PE32+ subsystem, storage, graphics, and boot mode overview.
- [`TROUBLESHOOTING.md`](TROUBLESHOOTING.md) — QEMU setup fixes, missing-file diagnostics, and known `v0.4.x` limitations.

## `0.5.0` Work Order & Milestone 31 (Baseline, CI Tiers & Reuse Controls)
- [`M34_STORAGE_EXT2_DESIGN.md`](M34_STORAGE_EXT2_DESIGN.md) — M34 7-row storage/ext2 contract (`> 4 GiB` files) & ReactOS `ros-ext2fs` audit.
- [`M34_MILESTONE_REPORT.md`](M34_MILESTONE_REPORT.md) — Formal M34 milestone report & `M34-T01`–`T11` verification matrix.
- [`M35_RUNTIME_LOADER_CFG_DESIGN.md`](M35_RUNTIME_LOADER_CFG_DESIGN.md) — M35 7-row runtime, loader, and transactional registry contract.
- [`M35_MILESTONE_REPORT.md`](M35_MILESTONE_REPORT.md) — Formal M35 milestone report & `M35-T01`–`T10` verification matrix.
- [`M36_NETWORK_SOCKETS_DESIGN.md`](M36_NETWORK_SOCKETS_DESIGN.md) — M36 7-row e1000/IPv4/ARP/ICMP/DHCPv4/DNS/UDP/TCP contract & ReactOS/lwIP audit.
- [`M36_MILESTONE_REPORT.md`](M36_MILESTONE_REPORT.md) — Formal M36 milestone report & `M36-T01`–`T10` verification matrix.
- [`M37_AUDIO_FULL_DUPLEX_DESIGN.md`](M37_AUDIO_FULL_DUPLEX_DESIGN.md) — M37 7-row AC'97 full-duplex audio & PCM mixer contract + ReactOS audit.
- [`M37_MILESTONE_REPORT.md`](M37_MILESTONE_REPORT.md) — Formal M37 milestone report & `M37-T01`–`T10` verification matrix.
- [`M38_WINE_DLL_DESIGN.md`](M38_WINE_DLL_DESIGN.md) — M38 Wine DLL integration (`shlwapi.dll`, `version.dll`) behavior contracts, qualification state machine & provenance audit.
- [`M38_MILESTONE_REPORT.md`](M38_MILESTONE_REPORT.md) — Formal M38 milestone report & `M38-T01`–`T10` verification matrix.
- [`M39_QT_QUALIFICATION_DESIGN.md`](M39_QT_QUALIFICATION_DESIGN.md) — M39 Qt Widgets & `QWINDOWS.DLL` qualification design, honest scope report & upstream Qt 5.15 audit.
- [`M39_MILESTONE_REPORT.md`](M39_MILESTONE_REPORT.md) — Formal M39 milestone report & `M39-T01`–`T08` verification matrix.
- [`M40_EXFAT_DESIGN.md`](M40_EXFAT_DESIGN.md) — *(Historical archive — exFAT shelved/removed `2026-12-13` UTC in favor of future `ext3`)* M40 exFAT volume support design.
- [`M40_MILESTONE_REPORT.md`](M40_MILESTONE_REPORT.md) — *(Historical archive — exFAT shelved/removed `2026-12-13` UTC in favor of future `ext3`)* Formal M40 milestone report.
- [`M41_INSTALLER_DESIGN.md`](M41_INSTALLER_DESIGN.md) — M41 installation engine, MBR/FAT32+ext2 layout (historical design also mentions subsequently shelved exFAT), atomic boot & official `Ape X` logo asset.
- [`M41_MILESTONE_REPORT.md`](M41_MILESTONE_REPORT.md) — Formal M41 milestone report & `M41-T01`–`T10` verification status.
- [`M42_GUI_INSTALLER_DESIGN.md`](M42_GUI_INSTALLER_DESIGN.md) — M42 graphical installer wizard, official `Ape X` logo framebuffer & integrated acceptance design.
- [`M42_MILESTONE_REPORT.md`](M42_MILESTONE_REPORT.md) — Formal M42 milestone report & `M42-T01`–`T08` verification status.
- [`M43_HARDENING_PROVENANCE_REPORT.md`](M43_HARDENING_PROVENANCE_REPORT.md) — Final `0.5.0` hardening, provenance, ELF `<8 MiB` gate & exact-media qualification report.
- [`M33_GDI_USER_DESIGN.md`](M33_GDI_USER_DESIGN.md) — M33 7-row GDI/USER & software display contract & ReactOS audit (`ros-win32ss-gdi`, `ros-freetype`).
- [`M33_MILESTONE_REPORT.md`](M33_MILESTONE_REPORT.md) — Formal M33 milestone report & `M33-T01`–`T12` verification matrix.
- [`M32_DRIVER_FOUNDATION_DESIGN.md`](M32_DRIVER_FOUNDATION_DESIGN.md) — M32 7-row shared-interface contract (9 driver areas) & 8-step ReactOS audit (`ros-null-drv`, `ros-remlock`, `ros-beep-drv`).
- [`M32_MILESTONE_REPORT.md`](M32_MILESTONE_REPORT.md) — Formal M32 milestone report & `M32-T01`–`T26` verification matrix.
- [`M31_BASELINE_REPORT.md`](M31_BASELINE_REPORT.md) — Formal 10-point M31 baseline & exit report (`M31-T01`–`T06`, CI-verified at `066c02f` Run #97 `32/2/0`).
- [`REUSE_POLICY.md`](REUSE_POLICY.md) — 8-step ReactOS-first procedure, 4 reuse decisions, source separation, MIT ↔ GPL/LGPL matrix, and 7-row shared-interface template.
- [`UPSTREAM_INVENTORY.md`](UPSTREAM_INVENTORY.md) — M31.2 pinned ReactOS (`9425bc517909906e8299c99653e2558c618a48bd`), Wine, and Qt candidate license/provenance inventory.
- [`INFRA_INVENTORY_M31.md`](INFRA_INVENTORY_M31.md) — Evidence-backed M31.3 audit of all 9 kernel/driver infrastructure areas.
- [`QUALIFICATION_PROFILES.md`](QUALIFICATION_PROFILES.md) — M31.4 QEMU VM, firmware, storage, display, input, NIC/audio comparison, and Wine/Qt target shortlist.
- [`../third_party/UPSTREAM_MANIFEST.json`](../third_party/UPSTREAM_MANIFEST.json) — Machine-verified upstream manifest checked by `tools/verify_m31_reuse_controls.py`.

## Release Management & Status
- [`RELEASE_NOTES_v0.4.1.md`](RELEASE_NOTES_v0.4.1.md) — `v0.4.1` (M30.1 planned deviation) interactive desktop polish release notes (CI-qualified at `8853b08`, Run #94; untagged).
- [`RELEASE_NOTES_v0.4.0.md`](RELEASE_NOTES_v0.4.0.md) — `v0.4.0` developer preview release notes (CI-qualified at `26a8cb7`, Run #93).
- [`RELEASE_CHECKLIST_v0.4.0.md`](RELEASE_CHECKLIST_v0.4.0.md) — Milestone 30 qualification matrix (`M30-T01`–`M30-T14`) and release record.
- [`RELEASE_PROCESS.md`](RELEASE_PROCESS.md) — Reproducible bundle build, qualification gates, tagging, and prerelease parity policy.
- [`STATUS.md`](STATUS.md) — Current project status distinguishing implemented, verified (Run #94), and published work.
- [`ROADMAP.md`](ROADMAP.md) — Complete M1–M30.1 verified history and active `M31`–`M42` (`0.5.0`) ReactOS-first work order.
- [`../CHANGELOG.md`](../CHANGELOG.md) — Chronological milestone changelog.
- [`../THIRD_PARTY_LICENSES.md`](../THIRD_PARTY_LICENSES.md) — Pinned upstream source commits, SHA-256 digests, and full third-party license texts.

## CI, i386 Preservation & Future PE32 Compatibility
- [`CI_POLICY.md`](CI_POLICY.md) — 3-tier CI architecture (`ci.yml`, `nightly.yml`, `release-candidate.yml`), `M31-T03` test registry, `226/226` negative self-tests, and Option 2/3 i386 criteria.
- [`I386_FREEZE_BASELINE.md`](I386_FREEZE_BASELINE.md) — Frozen standalone i386 baseline (`i386-freeze-v0.2.38c`, `42b154e`), preservation export, and manual reproduction.
- [`I386_SHARED_CODE_AUDIT.md`](I386_SHARED_CODE_AUDIT.md) — Refreshed classification of i386-only, shared, host-test, and PE32-reusable source files.
- [`PE32_ON_AMD64_COMPATIBILITY_PLAN.md`](PE32_ON_AMD64_COMPATIBILITY_PLAN.md) — Post-`v0.4.x` engineering plan for future 32-bit Windows PE32 compatibility on AMD64.
- [`I386_MEMORY_PROTECTION_POLICY.md`](I386_MEMORY_PROTECTION_POLICY.md) — Historical i386 PAE+NX memory protection contract.

## Subsystem & Milestone Engineering Policies
- [`RELEASE_HARDENING_M29_POLICY.md`](RELEASE_HARDENING_M29_POLICY.md) — M29 negative-path & lifecycle hardening (`EXTM29.EXE` / `EXTM29L.EXE`, verified Runs #91–#94).
- [`DESKTOP_EXTERNAL_APP_M28_POLICY.md`](DESKTOP_EXTERNAL_APP_M28_POLICY.md) — M28 **APEX DOC STUDIO** (`EXTM28.EXE`) desktop external app workflow.
- [`THIRD_PARTY_UTILITIES_M27_POLICY.md`](THIRD_PARTY_UTILITIES_M27_POLICY.md) — M27 unmodified upstream `md2html`, `minigzip`, and `xxd` qualification policy.
- [`GUI_BITMAP_CONTROLS_POLICY.md`](GUI_BITMAP_CONTROLS_POLICY.md) — M26 bitmap/DIB and reusable Win32 control suite contract.
- [`FILESYSTEM_NAMESPACE_POLICY.md`](FILESYSTEM_NAMESPACE_POLICY.md) — M25 writable FAT32 directory/find/CRT namespace contract.
- [`SYNC_AND_CONSOLE_REDIR_POLICY.md`](SYNC_AND_CONSOLE_REDIR_POLICY.md) — M24 synchronization objects and console redirection policy.
- [`GUI_INPUT_ROUTING_POLICY.md`](GUI_INPUT_ROUTING_POLICY.md) — M23 interactive window z-order, focus, and mouse/keyboard routing contract.
- [`INTEGRATED_WORKFLOW_POLICY.md`](INTEGRATED_WORKFLOW_POLICY.md) — M21 integrated XXD+FAT32+GUI workflow policy.
- [`GUI_AND_QMP_POLICY.md`](GUI_AND_QMP_POLICY.md) — M20 external Ring 3 GUI and QMP screendump oracle contract.
- [`PROCESS_AND_PIPE_POLICY.md`](PROCESS_AND_PIPE_POLICY.md) — Anonymous blocking pipe and child-process lifetime policy.
- [`WRITABLE_FAT32_POLICY.md`](WRITABLE_FAT32_POLICY.md) — Writable FAT32 persistence and `fsck.fat` verification contract.
- [`CONCURRENCY_AND_LOADER_LIFETIME_POLICY.md`](CONCURRENCY_AND_LOADER_LIFETIME_POLICY.md) — Concurrency, module lifetime, and unload semantics.
- [`DYNAMIC_MEMORY_AND_LOADER_POLICY.md`](DYNAMIC_MEMORY_AND_LOADER_POLICY.md) — Dynamic VM allocation and PE32+ loader policy.
- [`PREEMPTION_AND_SYNCHRONIZATION_POLICY.md`](PREEMPTION_AND_SYNCHRONIZATION_POLICY.md) — Preemptive scheduler and synchronization baseline.
- [`FILE_INPUT_AND_CRT_POLICY.md`](FILE_INPUT_AND_CRT_POLICY.md) — File input and clean-room `MSVCRT.DLL` policy.
- [`EXTERNAL_COMPATIBILITY_TARGET.md`](EXTERNAL_COMPATIBILITY_TARGET.md) — Clean-room external PE32+ compatibility target definition.
- [`THIRD_PARTY_UTILITY_COMPAT.md`](THIRD_PARTY_UTILITY_COMPAT.md) — Initial M16 `xxd` upstream compatibility record.
- [`LDR_DEPENDENCY_POLICY.md`](LDR_DEPENDENCY_POLICY.md) — DLL import/dependency graph contract.
- [`ROADMAP_M18_M21.md`](ROADMAP_M18_M21.md) — Historical M18–M21 phase roadmap archive.
