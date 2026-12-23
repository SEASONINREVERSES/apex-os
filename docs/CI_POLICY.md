# Paragon OS Multi-Tier CI Verification & i386 Transition Policy (`v0.4.5` Published / Post-M45 & M46)

This policy governs the GitHub Actions CI architecture for **Paragon OS** across **Fast Gate (`ci.yml`)**, **Nightly (`nightly.yml`)**, **Release Candidate (`release-candidate.yml`)**, **M45 verification workflows (`m45-chunk2.yml`, `m45-chunk3-container.yml`, `m45-wo8-qt-qual.yml`)**, and the dedicated **unreleased M46 workflow (`m46-virtio-gpu.yml` on open PR #2)**. It retains the **Option 2 i386 transition policy**, where **AMD64 (`x86_64`)** is the sole actively developed kernel target and the standalone **i386 (`x86-32`)** kernel is formally **deprecated** and preserved separately at tag `i386-freeze-v0.2.38c` (`42b154ea93884e05ad7ede6e60aeb91dc2568467`).

- **Published `v0.4.5` baseline (historical M44 closeout):** Published `2026-12-14T08:21:33Z` at [Release `v0.4.5`](https://github.com/SEASONINREVERSES/paragon-os/releases/tag/v0.4.5) (tag `02783a7` → `60093b9`; shipped binaries built from `3f562b1` / [RC Run #5 `49166917593`](https://github.com/SEASONINREVERSES/paragon-os/actions/runs/49166917593) `20/0/0` API & [CI Run #142 `49166920501`](https://github.com/SEASONINREVERSES/paragon-os/actions/runs/49166920501) `53/2/0` API). Published `v0.4.5` evidence establishes **kernel ELF repeatability** (`68a62d49...`), not byte-identical published media.
- **Merged post-release M45 (`main` `104667f`, [PR #1](https://github.com/SEASONINREVERSES/paragon-os/pull/1), tree-identical to `38534d6`, `2026-12-15`):**
  - [RC Run `49544491695`](https://github.com/SEASONINREVERSES/paragon-os/actions/runs/49544491695) (`release-candidate.yml`): PASS — digest-pinned offline WO 7 double-build media (kernel ELF, ISO, disk template, `.tar.gz`, `.zip`) + M30 + mandatory BGA WO 6.
  - [Chunk 2 Run `49541592315`](https://github.com/SEASONINREVERSES/paragon-os/actions/runs/49541592315) (`m45-chunk2.yml`): PASS — WO 3 GNU Make `4.3+` grouped targets, WO 4 Windows/Apex PE64 parity, and **WO 5 locked ABI contract & fixed-base refusal enforcement**.
  - [CI Run `49544577309`](https://github.com/SEASONINREVERSES/paragon-os/actions/runs/49544577309) (`ci.yml`): PASS — Fast Gate.
  - [WO 8 Run `49541592242`](https://github.com/SEASONINREVERSES/paragon-os/actions/runs/49541592242) (`m45-wo8-qt-qual.yml`): PASS — Windows x64 Qt 5.15.19 reference passed all 5 criteria; Paragon stopped at `loader` before entry under strict `\QUAL\` staging; Option 2 closed M45 assessment.
- **Unreleased M46 (open [PR #2](https://github.com/SEASONINREVERSES/paragon-os/pull/2) on `m46-virtio-gpu-2d`, head `f76d811`, not merged or published):** See §3.1 for the SHA-, run-, backend-, and artifact-separated M46 evidence matrix.
- **Important distinction on ABI enforcement:** **Printed ABI totals** (such as `331` unique core DLL exports printed in Fast Gate coverage summaries) are **informational counts, not ABI enforcement**. Live ABI signature/export enforcement and `IMAGE_FILE_RELOCS_STRIPPED` fixed-base refusal are enforced separately by **M45 WO 5** (`m45-chunk2.yml` + `tools/m45_wo5/`).
- **Important distinction on Fast Gate vs. RC Qualification:** A green Fast Gate (`ci.yml`) run or its `m30-release-bundle` upload is **never** RC qualification and **never** a substitute for a passing `release-candidate.yml` run.

## 1. Workflow Architecture (Fast Gate, Nightly, RC, M45 & Dedicated M46)

> **Binding Rule:** **All milestones run the Fast Gate.** Nightly, Release Candidate, and milestone-specific workflows provide additional coverage, **not** exemptions. Zero `continue-on-error` is permitted on any required gate. A skipped, blocked, or unverified mandatory check does **not** count as passed.

| Tier / Workflow | Workflow File | Triggers | Reproducibility / Scope Boundary |
| :--- | :--- | :--- | :--- |
| **Tier 1 — Fast Gate** | `.github/workflows/ci.yml` | Every `push` (`main`), `pull_request` (`main`), and `workflow_dispatch` | Full Stage-1 host tests, 64-bit ASan+UBSan & `-m32` loader/PE32 fuzzers, M31 reuse/license/sentinel gate, parameterized `verify_m43_release_audit.py`, AMD64 `RELEASE` + `RELAY=1` builds, deprecated `ARCH=i386` build-only smoke, M1–M29 QEMU/QMP/oracle suites, M30 bundle + 4-boot check, M44 GRUB `2.14` Checkpoint 1, M44-06 GUI installer QMP, M44-04 3-VM ISO-detached boot E2E, M44-08/09 isolated-peer UDP RTL8139 + playback-only AC'97 qual. *Does NOT perform offline WO 7 double-build or mandatory WO 6 RC gating.* |
| **Tier 2 — Nightly** | `.github/workflows/nightly.yml` | Daily schedule (`0 7 * * *` UTC) + manual `workflow_dispatch` | Toolchain version recording, M31 reuse check, host + ASan+UBSan + `-m32` suites, **`M31-T04` clean double-build check on `build/amd64/apex_krnl64.elf` (kernel ELF only — NOT full ISO/archive media)**, clean AMD64 + i386 builds, and 4-boot M30 check. |
| **Tier 3 — Release Candidate** | `.github/workflows/release-candidate.yml` | Manual `workflow_dispatch` (`expected_version`, `timeout_seconds`) | **Digest-pinned offline container (`--network=none`) WO 7 double-build** proving byte-identical `apex_krnl64.elf`, ISO, disk template, `.tar.gz`, and `.zip`; exact immutable RC bundle upload; dependent Job 2 verifying pre-qualification SHA-256, M30 4-boot space-path qualification, **mandatory WO 6 lifecycle / `#PF` containment / same-boot BGA desktop + `EXTM28.EXE` gate**, and post-qualification SHA-256 parity. **Never auto-tags.** |
| **M45 Parity & ABI** | `.github/workflows/m45-chunk2.yml` | `workflow_dispatch` (+ M45 branch push) | WO 3 GNU Make `4.3+` build checks, WO 4 independent Windows/Apex PE64 parity & guest SHA-256 provenance, and **WO 5 locked ABI contract & fixed-base refusal enforcement**. |
| **M45 Container / WO 8** | `.github/workflows/m45-chunk3-container.yml`, `.github/workflows/m45-wo8-qt-qual.yml` | Manual / path-scoped | Digest-pinned WO 7 build container publishing and scoped Windows x64/MinGW-w64 PE Qt reference + Paragon `\QUAL\` loader-boundary probe (`WO8_PE_QT_QUALIFICATION_CONTRACT.md`). |
| **Dedicated M46 Display *(Unreleased — PR #2)*** | `.github/workflows/m46-virtio-gpu.yml` *(on branch `m46-virtio-gpu-2d`)* | Branch push / `workflow_dispatch` | Builds AMD64 kernel & `host_m46test` (`9/9` + ASan/UBSan), runs `tools/m46_virtio_gpu/run_m46_qual.py` covering `M46-T01`–`T07` (`virtio-gpu-pci` 2D scanout, Start-menu delta, `W6LIFE.EXE`+`W6FLT.EXE`+Start-menu delta on `virtio-gpu`, and BGA fallback on `no_device` & `apex_virtio_gpu=fail`). Separate from RC offline WO 7 provenance. |

## 2. Active i386 Transition Policy (Option 2) — Default Checks vs. Manual Opt-Ins

| Area | Active Policy | Trigger / Enforcement |
| :--- | :--- | :--- |
| AMD64 builds and release-critical tests | **Required** (zero `continue-on-error`) | Every push/PR (`ci.yml`), `nightly.yml`, `release-candidate.yml` |
| **Default checkout i386 build smoke (`make ARCH=i386`)** | **Active on workflow checkout** (Option 2) | Every push/PR (`ci.yml`), `nightly.yml`, `release-candidate.yml` |
| **Default `-m32` host & PE32 tests (`host_pe32test`, `host_ldrtest`, `host_ldrfuzz`)** | **Required independently of the i386 kernel** | Every push/PR (`ci.yml`), `nightly.yml`, `release-candidate.yml` |
| **Manual opt-in #1 — Checkout `qemu-system-i386` 3-boot verification** | Runs `qemu-system-i386` (`pentium3,+nx`, fallback, `pentium` halt) against the **current workflow checkout** | Manual `workflow_dispatch` in `ci.yml` with `verify_i386_freeze_tag: true` only |
| **Manual opt-in #2 — Separate frozen-ref verifier (`tools/verify_i386_freeze.sh`)** | Clean-checkout reproduction of the **frozen tag/ref** (`inputs.i386_freeze_ref`, default `i386-freeze-v0.2.38c` / `42b154e`) | Manual `workflow_dispatch` in `ci.yml` with `verify_i386_freeze_tag: true` (or local Ubuntu `x86_64` run) |

> **Mandatory Disclosure (Option 2 — Build-Only i386 Smoke):**
> Current branches are compile-checked (`make ARCH=i386`) and `-m32` host-tested (`host_ldrtest`/`host_ldrfuzz` `20,000` ops + `host_pe32test`) on every push and PR, **but are not automatically booted on `qemu-system-i386`**. Both `qemu-system-i386` checkout booting and separate frozen-ref reproduction require manual `workflow_dispatch` (`verify_i386_freeze_tag: true`). The standalone i386 kernel is officially **deprecated**; **`i386-freeze-v0.2.38c` (`42b154e`, [CI Run #69](https://github.com/SEASONINREVERSES/paragon-os/actions/runs/47526285424/job/145693444952)) is the last verified boot baseline for i386.** Zero i386 source files have been deleted.

## 3. Active Qualification & M46 Evidence Registry

### 3.1 Unreleased M46 Qualification Evidence (Open PR #2 — Separated by SHA, Run, Backend & Artifact)

*Diff `5ddd3d4..f76d811` touches only `tools/m46_virtio_gpu/run_m46_qual.py` (`+59 / -33`), which is consumed exclusively by `.github/workflows/m46-virtio-gpu.yml` (not `release-candidate.yml`). Offline RC provenance (`5ddd3d4`) and milestone workflow provenance (`f76d811`) are kept strictly separate.*

| Test / Gate | Tested SHA | Workflow & Run | Display Backend | Artifact Type & Key Evidence | Verdict |
| :--- | :--- | :--- | :--- | :--- | :--- |
| `M46-T01` Host virtio-gpu unit + ASan/UBSan | `f76d811` | `m46-virtio-gpu.yml` [Run `49866969791`](https://github.com/SEASONINREVERSES/paragon-os/actions/runs/49866969791) | Host (`host_m46test`) | Job log (`9/9` + ASan/UBSan clean) | **PASS** |
| `M46-T02`–`T04` Virtio-GPU 2D init, non-black scanout & Start-menu delta | `f76d811` | `m46-virtio-gpu.yml` [Run `49866969791`](https://github.com/SEASONINREVERSES/paragon-os/actions/runs/49866969791) | `virtio-gpu-pci` 2D (`800x600x32`) | `m46-virtio-gpu-qual-artifacts` (ID `17032146800`): `m46_qual_report.json`, `qemu_m46_virtio_gpu.log`, PPMs (`480,000` non-black px, Start delta `50,466` px, `build_id=git-f76d811...`) | **PASS** |
| `M46-T05` Virtio-GPU WO 6 fixture, `#PF` containment & Start-menu response | `f76d811` | `m46-virtio-gpu.yml` [Run `49866969791`](https://github.com/SEASONINREVERSES/paragon-os/actions/runs/49866969791) | `virtio-gpu-pci` 2D (`800x600x32`) | `m46-virtio-gpu-qual-artifacts`: `qemu_m46_virtio_gpu_wo6.log`, PPMs (`W6LIFE.EXE` + `W6FLT.EXE` `CR2=0x1000`, `baseline_pool_live=19568`, same-boot Start delta `50,466` px) | **PASS (scoped)** |
| Post-fault independent app (`EXTM28.EXE`) launch & clean exit on `virtio-gpu` | — | *(not executed in `run_m46_qual.py`)* | `virtio-gpu-pci` 2D | No artifact on `virtio-gpu` | **`unverified`** |
| `M46-T06` & `M46-T07` Automatic BGA fallback (`no_device` & `apex_virtio_gpu=fail`) | `f76d811` | `m46-virtio-gpu.yml` [Run `49866969791`](https://github.com/SEASONINREVERSES/paragon-os/actions/runs/49866969791) | BGA (`-vga std`) | `m46-virtio-gpu-qual-artifacts`: `qemu_m46_bga_nodev.log`, `qemu_m46_bga_fail.log`, PPMs (`479,990` non-black px, Start delta `50,554` px each) | **PASS** |
| `M46-T08` Offline RC double-build, `build_id`, M30 & full BGA WO 6 (incl. `EXTM28.EXE`) | `5ddd3d4` | `release-candidate.yml` [Run `49858132059`](https://github.com/SEASONINREVERSES/paragon-os/actions/runs/49858132059) | BGA (`-vga std`) | `wo7-repro-metadata-v0.4.5` (ID `17028900659`) + `rc-qualification-artifacts-v0.4.5` (ID `17028816304`): `double_build_sha256=75e8fe9e...`, byte-identical ISO/disk/tar.gz/zip, `[BOOT64] build_id=git-5ddd3d4...` in all 5 M30/WO 6 serial logs, `wo6_lifecycle_report.json` (`EXTM28.EXE` clean exit + Start delta `48,706` px) | **PASS** |

### 3.2 Core Recurring Suites (`main` / `v0.4.5` + M45)

| Check / Suite | Workflow(s) | Arch Scope | Notes |
| :--- | :--- | :--- | :--- |
| Native Stage-1 host tests (`make host-check`), 64-bit ASan+UBSan & `-m32` (`host_ldrtest`, `host_ldrfuzz` `20,000` ops, `host_pe32test`) | Fast Gate, Nightly, RC, M45 Chunk 2 | Shared + PE32 (`-m32`) | Required independently of i386 kernel |
| M31 reuse controls, ReactOS pin, license & M29 sentinel (`verify_m31_reuse_controls.py`) | Fast Gate, Nightly, RC | Policy / Repo | `8/8` self-test |
| M31-T04 clean double-build check | Nightly (`nightly.yml`) | AMD64 | **Kernel ELF (`apex_krnl64.elf`) only** |
| WO 7 digest-pinned offline container double-build | RC (`release-candidate.yml`) | AMD64 | **Full media:** kernel ELF, ISO, disk template, `.tar.gz`, `.zip` |
| WO 3 Make `4.3+` grouped targets, WO 4 Windows/Apex PE64 parity, **WO 5 locked ABI & fixed-base refusal** | M45 Chunk 2 (`m45-chunk2.yml`) | AMD64 + Windows | Enforces ABI contracts (distinct from printed export counts) |
| WO 6 lifecycle, `#PF` containment & same-boot BGA desktop + `EXTM28.EXE` | RC (`release-candidate.yml`) | AMD64 (BGA) | Mandatory on exact immutable RC bundle (`\QUAL\` staging, `\APEX\` untouched) |
| M1–M30, M32–M39, M41–M42, M44 GRUB `2.14` / QMP installer / 3-VM ISO-detached boot / RTL8139 + AC'97 / parameterized M43 audit | Fast Gate (`ci.yml`) | AMD64 | Fast Gate only; not RC qualification |
| `make ARCH=i386` build-only smoke | Fast Gate, Nightly, RC | Deprecated i386 | Checkout build-only; `qemu-system-i386` & freeze verifier are manual opt-ins |

## 4. Historical M44 (`v0.4.5`) Negative Self-Test Ledger (`295/295`)

*Historical ledger preserved from the published `v0.4.5` (`3f562b1` / CI Run #142) M44 closeout (`286/286` automatic on push/PR + `9/9` manual i386 dispatch = `295/295`). Post-M44 suites (M45 WO 3–WO 8 and unreleased M46 `host_m46test` / `run_m46_qual.py`) are tracked separately in §3.*

| Suite | Command | Automatic on push/PR? | Mode | Mutations Rejected |
| :--- | :--- | :--- | :--- | ---: |
| AMD64 boot/security log verifier | `tools/verify_qemu_log.sh --self-test <log>` | Yes | Log-fed | `18/18` |
| M20–M30.1 log, QMP PPM, oracle, hardening & bundle verifiers | `verify_qemu_log.sh` + `run_m20..m30` + `build_release_bundle.py` | Yes | Standalone / Log-fed | `155/155` |
| M31 reuse controls, license & sentinel verifier | `tools/verify_m31_reuse_controls.py --self-test` | Yes | Standalone | `8/8` |
| M32–M39 & M41–M42 subsystem log verifiers (`10 × 6`; M40 exFAT removed) | `tools/verify_qemu_log.sh --m32..m42-self-test` | Yes | Standalone | `60/60` |
| M43 / M44-11 parameterized release audit verifier | `tools/verify_m43_release_audit.py --self-test` | Yes (Fast Gate + RC) | Standalone | `10/10` |
| M44 GRUB `2.14` GPG (`9/9`), transplant (`6/6`), QMP (`6/6`), Boot E2E (`4/4`), Net/Audio (`10/10`) | `tools/{verify_m44_*,run_m44_*} --self-test` | Yes | Standalone | `35/35` |
| **Historical M44 subtotal automatic on push/PR** | | | | **`286/286`** |
| i386 PAE+NX (`4/4`) & CPU fallback (`5/5`) log verifiers | `tools/verify_qemu_log.sh --i386*-self-test <log>` | Manual `workflow_dispatch` / freeze script | Log-fed | `9/9` |
| **Historical M44 total negative self-tests** | | | | **`295/295`** |

## 5. Historical M28 Reassessment & Criteria for Dropping Mainline `make ARCH=i386` (Option 3)

Across `5` consecutive post-freeze AMD64 milestones (`M23`–`M27`), `qemu-system-i386` consumed ~`56s` (`24.5%` of job runtime) and caught **`0`** shared-code defects. **Option 2 remains active with zero i386 source deletions.** Dropping the `make ARCH=i386` build-only requirement (**Option 3**) requires **all five** criteria below to be satisfied:

1. **Tag & preservation verified:** `v0.4.0`, `v0.4.1`, and `v0.4.5` are published against green runs, and `SEASONINREVERSES/paragon-os-i386` (rooted at `i386-freeze-v0.2.38c` / `42b154e`) is publicly accessible and verified (`M30-T03 PASS`).
2. **Concrete trigger on `main`:** Either an AMD64 architectural change requires non-trivial throwaway i386 kernel shims, **or** maintainers open a dedicated cleanup PR executing Bucket **B1** removal (`docs/I386_SHARED_CODE_AUDIT.md` §8).
3. **PE32 & `-m32` host validation MUST remain active (non-negotiable):** Removing `make ARCH=i386` **must NOT silently remove or disable** `host_pe32test` (64-bit ASan+UBSan and `-m32`), `host_ldrtest`, or `host_ldrfuzz` (`20,000` ops each).
4. **Separate reviewable PR:** Dropping `make ARCH=i386` (and any **B1** source removals) lands in its own dedicated PR separate from unrelated feature work, keeping `base/ntos/mm/pe.c`, `public/include/apex_pe.h`, `tools/host_pe32test.c`, `tools/mkpe32.py`, and `tools/verify_i386_freeze.sh` intact.
5. **Same-commit documentation update:** `README.md`, `docs/STATUS.md`, `docs/CI_POLICY.md`, and `docs/I386_SHARED_CODE_AUDIT.md` are updated in the same commit to state that `main` no longer builds `ARCH=i386`.
