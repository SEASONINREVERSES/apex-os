# Paragon OS — Historical Record

This document preserves the milestone chronology, earlier published pre-release baselines, and historical architecture/audit records of **Paragon OS (Paragon)** prior to `v0.5.0`. For the current `v0.5.0` project overview and quick start, see [`README.md`](../README.md).

## Published Pre-Release Baselines

| Release | Date (UTC) | Tag / Commit | Summary & Evidence |
| :--- | :--- | :--- | :--- |
| **`v0.4.5`** (AMD64 Developer Preview) | `2026-12-14` | Annotated tag `02783a7` → `60093b9` (shipped binaries built from `3f562b1` / [RC Run #5](https://github.com/SEASONINREVERSES/paragon-os/actions/runs/49166917593)) | 13 release assets including GPL corresponding source for GNU GRUB `2.14` and ReactOS `null.c`; verified kernel ELF repeatability, `331` locked core DLL exports, interactive GUI installer, ISO-detached `ext2` boot, isolated-peer RTL8139 UDP, and playback-only AC'97 audio. See [`RELEASE_NOTES_v0.4.5.md`](RELEASE_NOTES_v0.4.5.md) and [`M44_RELEASE_CLOSEOUT_REPORT.md`](M44_RELEASE_CLOSEOUT_REPORT.md). |
| **`v0.4.1`** | `2026-12-06` | `8853b08` ([CI Run #94](https://github.com/SEASONINREVERSES/paragon-os/actions/runs/47659446191)) | AMD64 developer preview baseline with `M30.1` release desktop polish and hardened VM bundle packaging. See [`RELEASE_NOTES_v0.4.1.md`](RELEASE_NOTES_v0.4.1.md). |
| **`v0.4.0`** | `2026-12-06` | `ebf019b` | First AMD64 desktop release preview (`M30`), separating default release boot from diagnostic and regression modes. See [`RELEASE_NOTES_v0.4.0.md`](RELEASE_NOTES_v0.4.0.md) and [`RELEASE_CHECKLIST_v0.4.0.md`](RELEASE_CHECKLIST_v0.4.0.md). |
| **`i386-freeze-v0.2.38c`** (Deprecated i386 Baseline) | Frozen | `42b154e` (mirrored in [`SEASONINREVERSES/paragon-os-i386`](https://github.com/SEASONINREVERSES/paragon-os-i386)) | Frozen standalone 32-bit (`x86-32`) kernel baseline; retained in CI as build-only smoke with manual `workflow_dispatch` QEMU opt-in. See [`I386_FREEZE_BASELINE.md`](I386_FREEZE_BASELINE.md) and [`I386_SHARED_CODE_AUDIT.md`](I386_SHARED_CODE_AUDIT.md). |

## Milestone Progression (`M1`–`M50`)

### Foundation & AMD64 Bring-Up (`M1`–`M30`)
- **`M1`–`M15`:** Initial i386 and AMD64 Long Mode bring-up, 4-level PML4 paging with strict W^X / `EFER.NXE`, Ring 3 `SYSCALL`/`SYSRET`, PE32+ loader (`KERNEL32.DLL`, `MSVCRT.DLL`, `USER32.DLL`, `GDI32.DLL`), and early QEMU boot verification.
- **`M16`–`M27`:** Unmodified upstream C utility execution (`XXD.EXE`, `MINIGZIP.EXE`, `MD2HTML.EXE`), dual-CR3 child processes, preemptive blocking scheduler (`FXSAVE`/`FXRSTOR`), synchronization primitives, anonymous stdio pipes, writable FAT32, and bitmap GUI controls.
- **`M28`–`M30`:** Desktop-launched **APEX DOC STUDIO** (`EXTM28.EXE`), release hardening (`M29`), formal i386 deprecation, and the `v0.4.0` / `v0.4.1` release desktop (`M30`).

### Storage, Drivers, Installer & `v0.4.5` Readiness (`M31`–`M44`)
- **`M31`:** Reuse, provenance, and licensing controls (`verify_m31_reuse_controls.py`), clean double-build verification, and upstream inventory ([`M31_BASELINE_REPORT.md`](M31_BASELINE_REPORT.md)).
- **`M32`–`M37`:** Driver framework foundation (`M32`), internal `GdiSurf`/`UserWm` graphics/window-manager layer (`M33`), 64-bit block storage and writable `ext2` (`M34`), runtime/loader/registry configuration (`M35`), isolated-peer RTL8139 networking (`M36`), and playback-only Intel ICH AC'97 audio (`M37`).
- **`M38`–`M39`:** Internal Paragon-native C11 prototypes (`wine_dll_m38.c`, `qt_widgets_m39.c` — preserved for internal regression coverage and explicitly distinct from upstream Wine and Qt libraries).
- **`M40` (Shelved):** Experimental exFAT support was shelved indefinitely and removed from the active tree at `d17fef7`; active filesystems are FAT32 (runtime/user partition) and `ext2` (sole supported bootable root partition).
- **`M41`–`M44`:** Kernel-mode installation engine (`M41`), 6-page graphical installer (`M42`), release hardening & provenance auditor (`M43`), and `v0.4.5` qualification closeout (`M44`: unmodified GNU GRUB `2.14` ISO-detached boot, 16-PNG QMP installer suite, RTL8139 8 KiB RX ring-wrap proof, and AC'97 DFT playback verification).

### Upstream PE64 Compatibility & `v0.5.0` Promotion (`M45`–`M50`)
- **`M45` (`104667f`, [PR #1](https://github.com/SEASONINREVERSES/paragon-os/pull/1)):** GNU Make `4.3+` grouped targets & depfiles, WO 4 Windows/Apex parity, WO 5 append-only DLL ABI contract enforcement (`331` locked `v0.4.5` ordinals), WO 6 zero-leak lifecycle and same-boot post-fault BGA desktop gating, WO 7 digest-pinned offline double-build media reproducibility, and WO 8 Windows PE Qt qualification contract.
- **`M46` (`b7cbc9b`, [PR #2](https://github.com/SEASONINREVERSES/paragon-os/pull/2)):** Modern Virtio 1.0 PCI `virtio-gpu` 2D (`800x600x32`, 2D-only) display driver with automatic BGA fallback (`no_device` / `init_failed`), deterministic offline `APEX_BUILD_ID`, and same-boot post-fault `EXTM28.EXE` parity on pure `virtio-gpu-pci`.
- **`M47` (`1ac2157`, [PR #4](https://github.com/SEASONINREVERSES/paragon-os/pull/4)):** Read-only VFAT LFN resolution, `O(1)`-pool streaming page-backed PE64 loader (`>= 34 MiB`), wide rebase arena (`2.5 GiB`), fixture-scoped DLL lookup with `\APEX\` anti-shadowing, topological `DllMain`, PE32+ static TLS dir 9, and guest-usable x64 `.pdata`/`UNWIND_INFO` virtual unwinding.
- **`M48` (`988c4b9`, [PR #5](https://github.com/SEASONINREVERSES/paragon-os/pull/5)):** Reproducibly built offline upstream Wine `10.0` (`2e9cb99369e5`, `LGPL-2.1-or-later`) `SHLWAPI.DLL` and `VERSION.DLL`, `LGPL-2.1` corresponding-source tarball, live QEMU `M48-T01`–`T06` + WO 6 zero-leak teardown, and native Windows NT parity.
- **`M49` (`eef1ce4`, [PR #6](https://github.com/SEASONINREVERSES/paragon-os/pull/6)):** Live upstream ICU-free Qt `5.15.2` (`WO8QT.EXE` + `platforms/qwindows.dll`) passing all 5 WO 8 criteria on both BGA `800x600x32` and pure `virtio-gpu` 2D with same-boot `gui-release` desktop recovery, `0` leaks, `671` core DLL exports (`331` locked `v0.4.5` ordinals intact), and `15` reproducible MIT Tier 2 DLLs (`102` exports).
- **`M50` (`fcd84b4`, [PR #7](https://github.com/SEASONINREVERSES/paragon-os/pull/7) + `v0.5.0` release preparation):** Unified exact-bundle Release Candidate qualification wiring M46–M49 onto the immutable WO 7 bundle, Nightly `M31-T04` fix, full documentation overhaul, and `v0.5.0` release qualification.

## Archived Reports & Complete Changelog

- [`CHANGELOG.md`](../CHANGELOG.md) — Detailed commit- and milestone-level change history.
- [`M44_RELEASE_CLOSEOUT_REPORT.md`](M44_RELEASE_CLOSEOUT_REPORT.md) and [`M44_CAPABILITY_MATRIX.md`](M44_CAPABILITY_MATRIX.md) — Historical `v0.4.5` closeout and scope reconciliation records.
- [`DOCS_INDEX.md`](DOCS_INDEX.md) — Complete index of all `M31`–`M49` design documents, milestone reports, and historical policy snapshots.
