# Apex OS Documentation Index

Navigation guide for all project documentation in `docs/` and the repository root.

## Start Here (`v0.4.0` Developer Preview)
- [`../README.md`](../README.md) — Project overview, verified baselines, quick build & boot links.
- [`QUICKSTART.md`](QUICKSTART.md) — Download, verify, boot, and run **APEX DOC STUDIO** end-to-end.
- [`ARCHITECTURE.md`](ARCHITECTURE.md) — High-level AMD64 kernel, PE32+ subsystem, storage, graphics, and boot mode overview.
- [`TROUBLESHOOTING.md`](TROUBLESHOOTING.md) — QEMU setup fixes, missing-file diagnostics, and known `v0.4.0` limitations.

## Release Management & Status
- [`RELEASE_NOTES_v0.4.1.md`](RELEASE_NOTES_v0.4.1.md) — `v0.4.1` (M30.1 planned deviation) interactive desktop polish release notes (candidate until tagged).
- [`RELEASE_NOTES_v0.4.0.md`](RELEASE_NOTES_v0.4.0.md) — `v0.4.0` developer preview release notes (CI-qualified at `26a8cb7`, Run #93).
- [`RELEASE_CHECKLIST_v0.4.0.md`](RELEASE_CHECKLIST_v0.4.0.md) — Milestone 30 qualification matrix (`M30-T01`–`M30-T14`) and release blockers.
- [`RELEASE_PROCESS.md`](RELEASE_PROCESS.md) — Reproducible bundle build, qualification gates, tagging, and prerelease parity policy.
- [`STATUS.md`](STATUS.md) — Current project status distinguishing implemented, verified, and published work.
- [`ROADMAP.md`](ROADMAP.md) — Phase history (M1–M30), M30.1 (`v0.4.1`) planned deviation, planned M31 CI restructuring, and future milestones.
- [`../CHANGELOG.md`](../CHANGELOG.md) — Chronological milestone changelog.
- [`../THIRD_PARTY_LICENSES.md`](../THIRD_PARTY_LICENSES.md) — Pinned upstream source commits, SHA-256 digests, and full third-party license texts.

## CI, i386 Preservation & Future PE32 Compatibility
- [`CI_POLICY.md`](CI_POLICY.md) — Required CI gates, Option 2 i386 policy through `v0.4.0`, and planned M31 transition criteria.
- [`I386_FREEZE_BASELINE.md`](I386_FREEZE_BASELINE.md) — Frozen standalone i386 baseline (`i386-freeze-v0.2.38c`, `42b154e`), preservation export, and manual reproduction.
- [`I386_SHARED_CODE_AUDIT.md`](I386_SHARED_CODE_AUDIT.md) — Refreshed classification of i386-only, shared, host-test, and PE32-reusable source files.
- [`PE32_ON_AMD64_COMPATIBILITY_PLAN.md`](PE32_ON_AMD64_COMPATIBILITY_PLAN.md) — Post-`v0.4.0` engineering plan for future 32-bit Windows PE32 compatibility on AMD64.
- [`I386_MEMORY_PROTECTION_POLICY.md`](I386_MEMORY_PROTECTION_POLICY.md) — Historical i386 PAE+NX memory protection contract.

## Subsystem & Milestone Engineering Policies
- [`RELEASE_HARDENING_M29_POLICY.md`](RELEASE_HARDENING_M29_POLICY.md) — M29 negative-path & lifecycle hardening (`EXTM29.EXE` / `EXTM29L.EXE`, verified Run #91).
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
