# Milestone 50 (`v0.5.0`) Promotion Readiness Checklist

**Status:** Phase 3 Release Candidate Qualification (`VERSION=0.5.0` on `m50-v050-release`; Phases 1 & 2 merged via [PR #7](https://github.com/SEASONINREVERSES/paragon-os/pull/7) at `fcd84b4`). Tagging and GitHub Release publication remain gated on a 100% green single-SHA `expected_version=0.5.0` RC run and explicit maintainer approval.

## 1. Unified Exact-Bundle RC Gates (Single Nominated SHA)

All gates below run against the **exact same immutable `rc-release-bundle-v${VER}`** produced offline (`--network=none`) by `.github/workflows/release-candidate.yml` inside the digest-pinned `BUILD_CONTAINER` (`ghcr.io/seasoninreverses/apex-os-build@sha256:b725d44aa8be14a2413cf87c458ecbd2fcff080c9c7c076d110a24d703eab596`):

| Gate | Workflow / Job | Acceptance Requirement | Pre-Bump Status (`eef1ce4`) |
| :--- | :--- | :--- | :--- |
| **WO 7 Double-Build & Manifest** | `release-candidate.yml` / `wo7-reproducible-rc-build` | Clean Build 1 == Clean Build 2 byte-for-byte (kernel ELF, ISO, disk template, `.tar.gz`, `.zip`), `SOURCE_DATE_EPOCH=1796515200`, `--network=none` | Verified on M45/M46; rerun on nominated `v0.5.0` SHA |
| **M30 + WO 6 Lifecycle & Desktop** | `release-candidate.yml` / `wo6-and-m30-qualification` | 4-boot M30 exact-media + `W6LIFE`/`W6FLT` 6 steady cycles (`0` leaks) + same-boot post-fault BGA desktop & `EXTM28.EXE` clean exit | Verified on M45/M46; rerun on nominated `v0.5.0` SHA |
| **M46 `virtio-gpu` 2D & BGA Fallback** | `release-candidate.yml` / `m46-virtio-gpu-rc-qual` + `m46-virtio-gpu.yml` | Pure `virtio-gpu-pci` `800x600x32` + `EXTM28.EXE` post-fault parity + BGA `no_device` & `init_failed` fallbacks | PASS on `b7cbc9b` (`50007626260`); wired into RC |
| **M47 PE64 Loader, VMM, LFN & ABI** | `release-candidate.yml` / `m47-pe64-loader-rc-qual` + `m47-pe64-loader-qual.yml` | `671` core DLL contracts (`331` locked `v0.4.5` ordinals intact), `34 MiB` streaming DLL, VFAT LFN, `.reloc`, TLS dir 9, `.pdata` unwind, `0` leaks | PASS on `eef1ce4` (`50406407944`); wired into RC |
| **M48 Wine `10.0` PE64 DLLs** | `release-candidate.yml` / `m48-wine-pe64-rc-qual` + `m48-wine-pe64-qual.yml` | `verify_wine_pin.py` PASS, offline `Build 1 == Build 2` `SHLWAPI.DLL` & `VERSION.DLL`, `LGPL-2.1` corresponding-source tarball, live QEMU `M48-T01`–`T06` + `0` leaks | PASS on `eef1ce4` (`50406407940`); wired into RC |
| **M49 Upstream ICU-Free Qt `5.15.2`** | `release-candidate.yml` / `m49-qt-windows-ref` + `m49-pe-qt-rc-qual` + `m49-pe-qt-qual.yml` | Exact SHA-256 `WO8QT.EXE` + `platforms/qwindows.dll` passing BGA `800x600x32` AND pure `virtio-gpu` 2D (`63,456` px `#1E50A0`→`#1E963C`, Escape `rc=0`, `0` leaks, same-boot `gui-release` recovery) | PASS on `eef1ce4` (`50406407864`); wired into RC |
| **Fast Gate CI (M44-04/06/08/09, M20–M43)** | `ci.yml` / `build-and-boot` | Host suites, M44-06 installer QMP, M44-04 ISO-detached `ext2` boot, M44-08 RTL8139, M44-09 AC'97, `EXTM12` W^X, `M31` & `M43` audits | PASS on `eef1ce4` (`50448260590`) |
| **Nightly Double-Build (`M31-T04`)** | `nightly.yml` / `nightly-qualification` | Clean double-build kernel reproducibility + 64-bit ASan/UBSan + `-m32` host suites + M30 | Fixed in M50 Commit 1 (`18a7be8`); verify post-merge |

## 2. Licensing & Corresponding-Source Audit (`v0.5.0`)

- **Original Paragon OS code & 15 M49 Tier 2 DLLs:** MIT License (`LICENSE`). Source-informed components are never labeled clean-room.
- **GNU GRUB `2.14` (`GPL-3.0-or-later`):** `COPYING.GPL-3.0` + unmodified `grub-2.14.tar.xz` & `grub-2.14.tar.xz.sig` shipped as GitHub Release assets alongside the bundle.
- **ReactOS `null.c` (`GPL-2.0-or-later`):** `COPYING.GPL-2.0` + `ros-null-drv-NOTICE.txt` + corresponding-source tarball shipped as GitHub Release assets.
- **Upstream Wine `10.0` (`LGPL-2.1-or-later`):** `COPYING.LGPL-2.1` + `third_party/wine/UPSTREAM_PIN.json` + `m48-wine-10.0-corresponding-source.tar.gz` (produced offline by `m48-wine-pe64-rc-qual`) shipped alongside any distributed Wine DLLs.
- **Upstream Qt `5.15.2` (`LGPL-3.0-only`):** **Qualification-only in CI** — NOT vendored in the repo and NOT bundled in the base `v0.5.0` release archive/ISO/disk template.

## 3. Explicit Scope Boundaries & Unqualified Items

- **Termux GNU Make `4.3+` on-device build:** Currently labeled **`unqualified`** (not yet executed on an Android/Termux device; Ubuntu x86_64 GNU Make `4.3+` is verified in CI).
- **Display scope:** QEMU BGA `800x600x32` and QEMU PCI `virtio-gpu` 2D `800x600x32` only (no 3D, dynamic resize, or bare-metal physical GPU claims).
- **Frozen baselines:** Published `v0.4.5` (`02783a7` → `60093b9`, shipped `3f562b1`), `m44-release-readiness`, and `i386-freeze-v0.2.38c` remain completely untouched.

## 4. Owner-Only Promotion Sequence (Not Executed Automatically)

1. Merge M50 readiness PR #7 to `main` (still `VERSION=0.4.5`) and verify `ci.yml` + `nightly.yml` green on `main`.
2. Obtain explicit maintainer authorization to bump `VERSION` and `public/include/apex_types.h` to `0.5.0` on a dedicated release commit.
3. Dispatch `release-candidate.yml` (`expected_version=0.5.0`) on that exact nominated SHA and verify all 7 jobs (`wo7`, `wo6+m30`, `m46`, `m47`, `m48`, `m49-win`, `m49-rc`) + `ci.yml` pass green on the exact same SHA and immutable bundle.
4. Obtain explicit maintainer authorization to create annotated tag `v0.5.0` and publish the immutable RC bundle + corresponding-source assets + post-upload SHA-256 re-download verification.
