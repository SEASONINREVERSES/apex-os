# Paragon OS Release Process (Post-M45 Policy)

This document defines how a Paragon OS AMD64 release candidate is built, qualified, and — upon explicit project maintainer authorization — tagged and published as a GitHub pre-release.

> **Latest Published Release (`v0.5.3`):** [Release `v0.5.3`](https://github.com/SEASONINREVERSES/paragon-os/releases/tag/v0.5.3) (published `2026-12-24T18:58:17Z`, `832d217` / PR #33, `28/28` CI gates green). Earlier baselines (`v0.5.2`, `v0.5.1.1`, `v0.5.1`, `v0.5.0`, `v0.4.5`) are indexed in [`docs/HISTORY.md`](HISTORY.md).

## 1. Core Principles & Non-Negotiable Rules

1. **Qualify the exact designated immutable bundle:** Publish **only** the exact immutable bundle produced and qualified by a single passing `release-candidate.yml` run. **Never substitute a local rebuild, a Fast Gate (`ci.yml`) artifact, or a different RC run.**
2. **Bundle upload or green Fast Gate is NOT RC qualification:** A green Fast Gate (`ci.yml`) run or an uploaded `m30-release-bundle` / `rc-release-bundle-*` artifact proves nothing by itself until all dependent qualification jobs on that **same RC run** succeed.
3. **Require dependent M30 and mandatory WO 6 checks on the same run:** Every maintainer-authorized release publication requires a passing `release-candidate.yml` run where Job 1 (WO 7 digest-pinned offline clean double-build) and dependent Job 2 (**exact-media M30 4-boot qualification** AND **mandatory WO 6 lifecycle, `#PF` containment & same-boot post-fault desktop gate**) both pass against the exact same immutable bundle.
4. **Verify pre- and post-qualification hashes:** Record and verify SHA-256 digests of the immutable RC bundle (`iso` and `disk-template.img`) **before** qualification and **after** qualification (proving zero mutation of the immutable inputs), plus full `SHA256SUMS` verification.
5. **Re-download parity verification after upload:** After uploading release assets to GitHub Releases, re-download every published asset into a clean temporary directory and assert byte-for-byte SHA-256 parity against the uploaded files.
6. **Never auto-tag or silently replace published assets:** Workflows never create Git tags. Tagging and publication require explicit maintainer authorization. Once published, never overwrite release tags or binaries in place; any follow-up fix requires a new version/tag.
7. **Corresponding-source & license compliance:** Any release distributing copyleft binaries (such as unmodified GNU GRUB `2.14` `GPL-3.0-or-later` and unmodified ReactOS `null.c` `GPL-2.0-or-later`, upstream Wine `10.0` `LGPL-2.1-or-later`, ICU-free Qt `5.15.2` `LGPL-3.0-only`, and UXP `MPL-2.0` notices) must ship matching corresponding source, verbatim SPDX license texts (`COPYING.GPL-2.0`, `COPYING.GPL-3.0`, `COPYING.LGPL-3.0`, `COPYING.MPL-2.0`), and a hashed provenance manifest.

## 2. Standard Release Bundle Assets

`tools/build_release_bundle.py` builds the release bundle under `build/amd64/release-v<VERSION>/`:

| Asset | Role |
| :--- | :--- |
| `apex-os-v<VERSION>-amd64.tar.gz` | Primary Linux/POSIX downloadable VM bundle |
| `apex-os-v<VERSION>-amd64.zip` | ZIP archive with identical payload bytes and Unix `0755` bit on `launch-apex-os.sh` |
| `apex-os-v<VERSION>-amd64.iso` | Standalone boot ISO (identical SHA-256 to the ISO inside both archives) |
| `apex-os-v<VERSION>-disk-template.img` | Standalone pristine `16 MiB` MBR + strict-8.3 FAT32 runtime disk template |
| `apex-os-v<VERSION>-SHA256SUMS.txt` | Top-level `sha256sum -c` checksum manifest for all four binary assets above |

Inside `apex-os-v<VERSION>-amd64/`:
- `apex-os-v<VERSION>-amd64.iso`, `apex-os-v<VERSION>-disk-template.img`
- `launch-apex-os.sh` (CI-qualified Linux/POSIX launcher) and `launch-apex-os.bat` (Windows convenience launcher, untested in CI)
- `QUICKSTART.md`, `LICENSE`, `THIRD_PARTY_LICENSES.md`, `NOTICES.txt`, `MANIFEST.json`, `SHA256SUMS`

Published releases additionally attach corresponding source & provenance archives (e.g., for `v0.4.5`: `apex-os-3f562b1-corresponding-source.tar.gz`, `grub-2.14.tar.xz`, `grub-2.14.tar.xz.sig`, `COPYING.GPL-2.0`, `COPYING.GPL-3.0`, `ros-null-drv-NOTICE.txt`, qualification artifacts, and `apex-os-v0.4.5-SOURCE-AND-PROVENANCE-SHA256SUMS.txt`).

## 3. Required Qualification Gates Before Owner-Authorized Publication

1. **Same-run Release Candidate Qualification (`release-candidate.yml`):**
   - **Job 1 (`wo7-reproducible-rc-build`):** `VERSION == expected_version`, digest-pinned build container (`--network=none`, zero live `apt-get`), OpenPGP-verified GNU GRUB `2.14`, two independent clean builds producing byte-identical `apex_krnl64.elf`, ISO, disk template, `.tar.gz`, and `.zip`, plus manifest & provenance upload (`wo7-repro-metadata-v<VERSION>`).
   - **Job 2 (dependent on Job 1):** Downloads the exact immutable `rc-release-bundle-v<VERSION>`, records **pre-qualification SHA-256 hashes**, runs **M30 4-boot exact-media qualification** in a path with spaces, runs the **mandatory WO 6 lifecycle, `#PF` containment & same-boot post-fault desktop gate** (`docs/WO6_LIFECYCLE_CONTRACT.md`, staging strictly in disposable `\QUAL\` with `\APEX\` untouched), and re-verifies **post-qualification SHA-256 hashes**.
2. **Supporting CI Gates on the Same Candidate Commit:**
   - Fast Gate (`ci.yml`) green (incl. M44 GRUB `2.14`, M44-06 GUI installer QMP, M44-04 3-VM ISO-detached `ext2` boot, M44-08/09 RTL8139 + AC'97, parameterized `verify_m43_release_audit.py`, and Option 2 `ARCH=i386` / `-m32` checks).
   - M45 Chunk 2 (`m45-chunk2.yml`) WO 3/4/5 checks green (ABI contract & fixed-base refusal enforcement) and any milestone-specific gates (e.g., `m46-virtio-gpu.yml` once merged).
3. **Owner Promotion Checklist:**
   - Download the exact immutable bundle from the passing RC run (no substitute rebuild).
   - Verify local pre-upload SHA-256 sums and corresponding-source archives.
   - Only after explicit maintainer approval: create & push the annotated tag, publish the GitHub Release, and run **re-download SHA-256 parity verification** against every uploaded asset.

## 4. Historical Reference: `v0.4.0` Publisher Script (`tools/publish_v040_release.sh`)

> **Historical notice:** The `v0.4.0` / `v0.4.1` publisher scripts (`tools/publish_v040_release.sh`, `tools/publish_v041_release.sh`) and `M30-T12`/`M30-T14` walkthrough steps below are **historical `v0.4.0`–`v0.4.1` instructions** preserved for provenance. They predate M44 GPL corresponding-source packaging and M45 WO 6/WO 7 RC qualification and **must not** be used verbatim to publish post-M45 releases.

Historically for `v0.4.0`:
- `bash tools/publish_v040_release.sh --verify-archive-only` verified `M30-T03` (`SEASONINREVERSES/paragon-os-i386` tag `i386-freeze-v0.2.38c` → `42b154ea93884e05ad7ede6e60aeb91dc2568467`).
- `bash tools/publish_v040_release.sh --bundle-dir ./dist-v0.4.0 --commit <QUALIFIED_SHA> [--dry-run]` checked clean working tree, `VERSION == 0.4.0`, `SHA256SUMS`, refused overwriting an existing `v0.4.0` tag, published the prerelease, and re-downloaded assets to verify byte-for-byte SHA-256 parity.
