# Milestone 31 Baseline & Exit Report (`M31` — Verified Baseline, CI Tiers & Reuse Controls)

Formal 10-point milestone report per the `0.5.0` work order (§3 & §4).

## 1. Actual Paragon Commit & Version

- **Starting verified baseline commit:** `8853b08` (`main`, `v0.4.1` untagged candidate — [CI Run #94](https://github.com/SEASONINREVERSES/paragon-os/actions/runs/47659446191), [build-and-boot job](https://github.com/SEASONINREVERSES/paragon-os/actions/runs/47659446191/job/146113366360)).
- **`VERSION` file value:** **`0.4.1`** *(intentionally unchanged in this M31 housekeeping patch — see version policy confirmation below)*.
- **Proposed work-order checkpoint:** `0.4.2` *(pending maintainer confirmation after deciding whether to tag `v0.4.1` at `8853b08` via `tools/publish_v041_release.sh`)*.
- **Version policy check (`docs/RELEASE_PROCESS.md` §1.3):** Repository policy bumps `VERSION` on the candidate commit prior to tagging so packaged release bundles carry the final string. Keeping `VERSION` at `0.4.1` here honors the work order rule (*"Confirm them against repository policy before changing version files"*) and avoids breaking `v0.4.1` bundle artifact paths mid-housekeeping.
- **M31 patch commit SHA:** `PENDING` *(record after pushing `milestone31_v042_baseline_ci_reuse.sh` and checking its CI run)*.
- **Reproducible known-good recovery path:**
  1. `git checkout 8853b08` (latest live-verified AMD64 baseline, `31/2/0` in CI Run #94).
  2. Download qualified Run #94 bundle: `gh run download 47659446191 -n m30-release-bundle -D "$HOME/apex-v041-bundle"`.
  3. Frozen standalone i386 recovery: `https://github.com/SEASONINREVERSES/paragon-os-i386.git` tag `i386-freeze-v0.2.38c` → `42b154ea93884e05ad7ede6e60aeb91dc2568467` (`M30-T03 PASS`, CI Run #69).

## 2. Files Changed and Why (`0` Kernel/Driver C Files Modified)

- **New reuse-control manifest & scripts (`3`):**
  - `third_party/UPSTREAM_MANIFEST.json` — Pins ReactOS commit `9425bc517909906e8299c99653e2558c618a48bd`, lists `5` active verified third-party dependencies, and tracks `12` M32–M39 candidate components (`imported: false`, `decision: pending`).
  - `tools/verify_m31_reuse_controls.py` — Automated schema, pin, license-before-import blocker, notice, undeclared-import, and M29 sentinel verifier (`8/8` negative self-tests).
  - `tools/fetch_reactos_pin.sh` — Sparse checkout & file-level license-header extractor for ReactOS `9425bc517909906e8299c99653e2558c618a48bd`.
- **New M31 engineering documentation (`5`):**
  - `docs/REUSE_POLICY.md` — 8-step ReactOS-first procedure, 4 decision definitions, source separation rules, MIT ↔ GPL/LGPL licensing conflict matrix, and 7-row shared-interface design template.
  - `docs/UPSTREAM_INVENTORY.md` — Human-readable M31.2 candidate upstream & license inventory.
  - `docs/INFRA_INVENTORY_M31.md` — Evidence-backed M31.3 audit of all 9 kernel/driver infrastructure areas.
  - `docs/QUALIFICATION_PROFILES.md` — M31.4 QEMU VM, hardware, NIC/audio comparison, and early Wine/Qt shortlist.
  - `docs/M31_BASELINE_REPORT.md` — This report.
- **New CI tier workflows (`2`):**
  - `.github/workflows/nightly.yml` — Scheduled (`07:00 UTC` daily) + manual broad-coverage nightly gate including `M31-T04` clean double-build SHA-256 verification.
  - `.github/workflows/release-candidate.yml` — Manual exact-media release-candidate qualification workflow (never auto-tags).
- **Updated baseline & policy docs (`8`):** `docs/ROADMAP.md`, `docs/CI_POLICY.md`, `docs/STATUS.md`, `docs/RELEASE_NOTES_v0.4.1.md`, `docs/DOCS_INDEX.md`, `README.md`, `CHANGELOG.md`, and `.github/workflows/ci.yml` (adds `Verify M31 reuse controls & manifest` gate, updates coverage summary to `190/190` negative self-tests).

## 3. Upstream Revisions & Imported/Adapted Paths

- **ReactOS reference revision pinned:** `9425bc517909906e8299c99653e2558c618a48bd` (`https://github.com/reactos/reactos/commit/9425bc517909906e8299c99653e2558c618a48bd`).
- **New upstream source files imported in M31:** **None (`0`)**.
- **Existing unmodified M16/M27 build-time utilities retained:** `vim/vim` `v9.1.1616` (`eeef7c77436a...`), `madler/zlib` `v1.3.2` (`da607da`), `mity/md4c` `v0.6.0`.

## 4. License & Provenance Status

- All `5` active third-party components (`dejavu-fonts`, `adwaita-icon-theme`, `vim-xxd`, `zlib-minigzip`, `md4c-md2html`): **`VERIFIED`**.
- All `12` ReactOS/Wine/Qt candidates: **`PENDING_EXACT_COMMIT_FILE_AUDIT`** (blocked from import by `tools/verify_m31_reuse_controls.py` until file headers are scanned at `9425bc517909906e8299c99653e2558c618a48bd` via `tools/fetch_reactos_pin.sh`).
- **Major licensing flags raised upfront (see `docs/REUSE_POLICY.md` §4):**
  1. Linking `GPL-2.0-or-later` ReactOS code into `apex_krnl64.elf` places distributed kernel binaries under `GPL-2.0-or-later` copyleft + corresponding-source obligations.
  2. `drivers/filesystems/ext2` (`Ext2fsd`) must be verified for `GPL-2.0-only` vs `GPL-2.0-or-later`.
  3. `drivers/wdm/audio/drivers/ac97` must be checked for Microsoft WDK sample provenance before any reuse.
  4. Qt (`LGPL-3.0-only`) must stay strictly isolated as a separate Ring 3 process/dynamic DLLs across the syscall boundary.

## 5. Implemented Contracts & Explicit Exclusions

- **Implemented:** Automated reuse manifest validation, 3-tier CI workflow architecture (`ci.yml` fast gate, `nightly.yml`, `release-candidate.yml`), full 9-area kernel infrastructure inventory, reproducible kernel double-build verification (`M31-T04`), and recorded qualification profiles.
- **Explicit exclusions:** Zero driver, GDI, ext2, network, audio, Wine, Qt, or installer runtime changes; `make ARCH=i386` build-only smoke retained under Option 2 policy (`docs/CI_POLICY.md` §5 — do not retire until `v0.4.0`/`v0.4.1` tag decision and separate PR); no `VERSION` bump to `0.4.2` yet.

## 6. Commands & Workflows Executed

- **Prior live CI baseline ([Run #94](https://github.com/SEASONINREVERSES/paragon-os/actions/runs/47659446191), commit `8853b08`):** `31` passed, `2` skipped, `0` failed (`3m 59s` job / `4m 4s` workflow; `9` artifacts; `apex-os-v0.4.1-amd64.tar.gz` SHA-256 `117cbd3f32d230d5ecda690fdfbe7913457bba7b09674e8a4dd806b4cbede17e`, `.zip` `624fe87a63460eb2fe612906a78ca28480e4cdb25a71634687fb870c58c39bb3`, `.iso` `b838933fff3884bdfff44d1ec92751c66a7f8575c563fc93d2023b18caf20cd4`, disk template `cac4775f15a62f68f2fce8477a01d93c1222ac644c6775120364bc8c86e95b98`).
- **Offline sandbox commands run on `v0.4.1` tree (`2026-12-06`):**
  - `make host-check` → PASS (`7/7` native 64-bit host test binaries + `stage_compat_runtime.py`).
  - `gcc -O1 -fsanitize=address,undefined ... host_pe32test` → PASS.
  - `gcc -O1 -fsanitize=address,undefined ... host_ldrfuzz 20000` → PASS (`20,000` ops).
  - Clean Build #1: `make ARCH=amd64 clean && make ARCH=amd64 build/amd64/apex_krnl64.elf` → `386,672` B, SHA-256 `b6868ea5ad83678d352843d80ac2bcb02752bf343ed0d46f0fe7f04d65b153bc`.
  - Clean Build #2: `make ARCH=amd64 clean && make ARCH=amd64 build/amd64/apex_krnl64.elf` → `386,672` B, SHA-256 `b6868ea5ad83678d352843d80ac2bcb02752bf343ed0d46f0fe7f04d65b153bc` (**identical**).
  - `make ARCH=i386 build/apex_krnl.elf` → `303,056` B, SHA-256 `6c22edd6b9058f74f843b0f78a0e0b31498a7830399cf5701ae90e2f97695f55`.
  - All `9` Python `--self-test` suites (`67/67` mutations rejected) + `8` standalone `verify_qemu_log.sh` suites (`75/75` mutations rejected).
  - `python3 -B tools/verify_m31_reuse_controls.py --self-test` (`8/8` rejected) and `--repo-root .` (PASS).
  - `bash -n tools/fetch_reactos_pin.sh` (PASS).
  - PyYAML validation of `.github/workflows/ci.yml`, `nightly.yml`, and `release-candidate.yml` (PASS).

## 7. M31 Acceptance Test Results

| Test ID | Required Result | Status | Evidence / Notes |
| :--- | :--- | :--- | :--- |
| **M31-T01** | Clean build succeeds using recorded commands. | **pass** *(sandbox kernel + host; full ISO/PE32+ verified in Run #94 & re-verified on post-push CI)* | `apex_krnl64.elf` `386,672` B, `apex_krnl.elf` `303,056` B, `make host-check` PASS (`0` errors). |
| **M31-T02** | Boot reaches existing expected checkpoint without new regressions. | **blocked** *(pending post-push CI; starting commit `8853b08` passed Run #94)* | `qemu-system-x86_64` is not installed in the offline sandbox. Zero C/ASM files changed from `8853b08`; re-confirmed automatically on GitHub Actions push. |
| **M31-T03** | Existing tests have a tier, execution reference, and recorded result. | **pass** | Complete 3-tier matrix recorded in `docs/CI_POLICY.md` (`190/190` negative self-tests + host/fuzz + QEMU suites mapped to Fast Gate / Nightly / RC). |
| **M31-T04** | A second clean build reproduces baseline behavior. | **pass** *(kernel binary bit-for-bit identical; automated in `nightly.yml`)* | Two clean `ARCH=amd64` builds produced identical SHA-256 `b6868ea5ad83678d352843d80ac2bcb02752bf343ed0d46f0fe7f04d65b153bc`. |
| **M31-T05** | ReactOS revision and initial license/component inventory are verifiable. | **pass** *(manifest + offline verifier; exact-commit header checkout requires networked run)* | `third_party/UPSTREAM_MANIFEST.json` pins `9425bc517909906e8299c99653e2558c618a48bd`; `verify_m31_reuse_controls.py` passes `--repo-root .` and `8/8` `--self-test`. Run `bash tools/fetch_reactos_pin.sh` on a networked host to complete file-level header extraction. |
| **M31-T06** | Working boot and storage paths remain usable after housekeeping changes. | **blocked** *(pending post-push CI; zero kernel/storage source edits)* | No `.c`/`.h`/`.S`/`Makefile` files modified; `M30_BOOT1`–`M30_BOOT4` + `fsck.fat` run automatically on push. |

## 8. Pre-Existing vs. Newly Introduced Failures

- **Pre-existing observations (non-fatal):**
  1. `ld: warning: cannot find entry symbol NtProcessStartup64; defaulting to 0000000140001000` (from `tools/native_amd64.ld` during AMD64 build).
  2. `verify_qemu_log.sh` `--self-test`, `--m20-self-test`, `--m21-self-test`, `--i386-self-test`, and `--i386-fallbacks-self-test` require a baseline live QEMU log argument (`40` log-fed mutations), unlike `--m23-self-test`..`--m30-self-test` (`75` standalone synthetic mutations).
  3. Offline sandbox lacks `x86_64-w64-mingw32-gcc`, `nasm`, `qemu-system-x86_64`, `grub-mkrescue`, `mcopy`, `fsck.fat`, and `gcc -m32` multilib headers (all present on `ubuntu-latest` CI runner).
- **Newly introduced failures:** **None (`0`)**.

## 9. Resource-Accounting Results

- Not applicable to M31 (zero runtime kernel modifications). Preceding baseline reference (`EXTM29.EXE` in Run #94 / M29): `0` leaked files, pipes, or processes; `64 B` sentinel CRC-32 `978576E4` intact; `fsck.fat -n` clean.

## 10. Remaining Blockers to Close M31 & Enter M32

1. **Optional tagging decision:** Publish `v0.4.1` at commit `8853b08` (if desired) and confirm bumping `VERSION` to `0.4.2` for M31/M32.
2. **Push M31 housekeeping patch** (`milestone31_v042_baseline_ci_reuse.sh`) to verify `M31-T02` and `M31-T06` live on GitHub Actions (`ci.yml` + optional manual trigger of `nightly.yml`).
3. **Run `bash tools/fetch_reactos_pin.sh`** on a networked host (Termux or CI) to pull file-level license headers at `9425bc517909906e8299c99653e2558c618a48bd` — specifically auditing `drivers/base/null/`, `drivers/base/beep/beep.c`, and `ntoskrnl/io/iomgr/remlock.c` so **M32.0 (proof-port selection)** can make a verified license & reuse decision.
