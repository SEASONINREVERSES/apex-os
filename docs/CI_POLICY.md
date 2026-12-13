# Apex OS / Ape X 3-Tier CI Verification & i386 Transition Policy (`M31` / `0.5.0` Cycle)

This policy governs the **3-tier GitHub Actions CI architecture** established in **Milestone 31** and retains the **Option 2 i386 transition policy** where **AMD64 (`x86_64`)** is the sole actively developed kernel target and the standalone **i386 (`x86-32`)** kernel is formally **deprecated** and preserved separately from tag `i386-freeze-v0.2.38c` (`42b154ea93884e05ad7ede6e60aeb91dc2568467`).

- **Latest verified live CI baseline:** **`v0.4.1` (M30.1 Interactive Desktop Polish, commit `8853b08`)** — [CI Run #94](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47659446191) ([job](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47659446191/job/146113366360)): **`31` passed, `2` skipped** (manual-dispatch i386 steps), **`0` failed**; job **`3m 59s`**, workflow **`4m 4s`**, M30.1 step **`23s`**; **`9` uploaded artifacts** (`m20` `74.8 KB`, `m21` `116 KB`, `m23` `180 KB`, `m26` `177 KB`, `m28` `439 KB`, `m29` `7.64 KB`, `m30-qualification-artifacts` `458 KB`, `m30-release-bundle` `11.5 MB`, `qemu-guest-logs` `7.78 KB`).
- **Prior verified baselines:**
  - `v0.4.0` M30 GUI flicker fix (`26a8cb7`): [Run #93](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47656629110) ([job](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47656629110/job/146104446313), `31/2/0`, `3m 47s` job / `3m 51s` wf, `9` artifacts).
  - `v0.4.0` M30 initial (`ebf019b`): [Run #92](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47649768873) (`31/2/0`, `3m 46s` job / `3m 49s` wf).
  - `v0.4.0-rc1` M29 (`1a9725d`): [Run #91](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47635646610) ([job](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47635646610/job/146038055725), `28/2/0`, `3m 35s` job / `3m 40s` wf, `7` artifacts, `15` PE32+ images / `648` imports).
  - `v0.3.5-m28` (`4421aa4`): [Run #87](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47623642065/job/146000082684) (`26/2/0`, `3m 5s` job / `3m 8s` wf).
  - `v0.3.4-m27` (`eaffab9`): [Run #84](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47594243951/job/145907414005) (`25/1/0`, `3m 53s` wf).
  - `v0.3.3-m26` (`37fbf62`): [Run #79](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47577476149/job/145853999553) (`23/1/0`, `3m 50s` wf).
  - `v0.3.2-m25` (`2c5e846`): [Run #75](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47555551138/job/145784847620#step:41:1) (`21/1/0`, `2m 58s`).
  - `v0.3.1-m24` (`dd49763`): [Run #72](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47546778262/job/145757052359) (`20/1/0`, `3m 15s`).
  - `v0.3.0-m23` (`f64f32d`): [Run #71](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47539760515/job/145735136798) (`19/1/0`, `3m 13s`).
  - `v0.2.39-m22` (`f1b8414`): [Run #70](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47535333407).
  - Frozen i386 baseline `v0.2.38c` (`42b154e`): [Run #69](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47526285424/job/145693444952) (`17/17`, `2m 57s`).
- **M31 housekeeping patch (current tree, `VERSION` held at `0.4.1`):** Adds `Verify M31 reuse controls & manifest` to `ci.yml` (`8/8` negative self-tests, raising repository totals to **`190/190`**), introduces `.github/workflows/nightly.yml` (with automated `M31-T04` clean double-build SHA-256 check) and `.github/workflows/release-candidate.yml`, and maps every existing test below (`M31-T03`). **Zero `.c`/`.h`/`.S`/`Makefile` files modified.** Live post-push CI execution is pending push.

## 1. Three-Tier CI Architecture (`M31` – `M42`)

> **Binding Rule:** **All milestones run the Fast Gate.** “Nightly” and “Release Candidate” identify additional coverage, **not** exemptions. Zero `continue-on-error` is permitted on any required gate. A skipped or blocked mandatory test does **not** count as passed.

| Tier | Workflow File | Triggers | Required Milestones | Purpose & Scope |
| :--- | :--- | :--- | :--- | :--- |
| **Tier 1 — Fast Gate** | `.github/workflows/ci.yml` | Every `push`, `pull_request`, and `workflow_dispatch` | **All (`M31`–`M42`)** | Full Stage-1 host tests, 64-bit ASan+UBSan & `-m32` loader/PE32 fuzzers, M31 reuse/license/sentinel verifier, AMD64 `RELEASE` + `RELAY=1` builds, deprecated `ARCH=i386` build-only smoke, M1–M29 QEMU/QMP/oracle suites, M30.1 bundle + 4-boot qualification, and `181/181` automatic negative self-tests. |
| **Tier 2 — Nightly** | `.github/workflows/nightly.yml` | Daily schedule (`0 7 * * *` UTC) + manual `workflow_dispatch` | `M32`–`M40` (+ `M31-T04` double-build) | Toolchain version recording, M31 reuse verification, full host + ASan+UBSan + `-m32` suites, **`M31-T04` clean double-build SHA-256 reproducibility check** on `build/amd64/apex_krnl64.elf`, clean AMD64 + i386 builds, 4-boot exact-media bundle qualification, and future long-running driver/ext2/net/audio/Wine/Qt/installer soak tests. |
| **Tier 3 — Release Candidate** | `.github/workflows/release-candidate.yml` | Manual `workflow_dispatch` (`expected_version` input) | `M41` (`0.5.0-rc1`), `M42` (`0.5.0`), and point releases | Enforces `VERSION == expected_version`, M31 reuse gate, full host/sanitizer/`-m32` checks, clean double-build SHA-256 check, exact-media bundle generation, `sha256sum -c` verification, 4-boot space-path qualification, and RC artifact uploads. **Never auto-tags.** |

## 2. Active i386 Transition Policy (Option 2)

| Area | Active Policy | Enforcement |
| :--- | :--- | :--- |
| AMD64 builds and release-critical tests (M1–M31) | **Required** (zero `continue-on-error`) | Every push and pull request (`ci.yml`) |
| `make ARCH=i386` (build-only smoke) | **Retained through Option 2** (see §5 criteria) | Every push and pull request (`~5s`) + `nightly.yml` + `release-candidate.yml` |
| PE32 and `-m32` host tests (`host_pe32test`, `host_ldrtest`, `host_ldrfuzz`) | **Required independently of the i386 kernel** | Every push/PR (`ci.yml`), `nightly.yml`, and `release-candidate.yml` |
| Automatic `qemu-system-i386` boots | **Retired** from ordinary push/PR CI | Manual `workflow_dispatch` (`verify_i386_freeze_tag: true`) only |
| Frozen i386 reproduction | **Preserved** (`tools/verify_i386_freeze.sh` + `SEASONINREVERSES/apex-os-i386`) | Manual `workflow_dispatch` or local Ubuntu `x86_64` run |

> **Mandatory Disclosure (Option 2 — Build-Only i386 Smoke on `main`):**
> Current `main` is compile-checked (`make ARCH=i386`) and `-m32` host-tested (`host_ldrtest`/`host_ldrfuzz` `20,000` ops + `host_pe32test`) on every push and PR, **but current `main` is not automatically booted on `qemu-system-i386`**. The standalone i386 kernel is officially **deprecated**. **`i386-freeze-v0.2.38c` (`42b154e`, [CI Run #69](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47526285424/job/145693444952)) is the last verified boot baseline for i386.** Zero i386 source files have been deleted.

## 3. Complete Test & Check Registry (`M31-T03`)

Every existing test has an assigned tier, execution reference, and recorded baseline result:

| Check / Suite | Tier | Execution Reference | Arch Scope | Recorded Baseline Result |
| :--- | :--- | :--- | :--- | :--- |
| Native Stage-1 host tests (`tjfutil`, `sehtest`, `apextest`, `ldrtest`, `k32test`, `w32test`, `compat15d`, `stage_compat_runtime.py`) | Fast Gate, Nightly, RC | `make host-check` | Shared / Host 64-bit | **PASS** (Run #94 `8853b08` + M31 offline: `7/7` binaries + `6 native, 16 Wine, 5 Qt, 0 staged`) |
| 64-bit ASan+UBSan `host_ldrfuzz` (`20,000` ops) & `host_pe32test` | Fast Gate, Nightly, RC | `ci.yml` / `nightly.yml` ASan step | Shared + PE32 (`B3`/`B4`) | **PASS** (Run #94 `8853b08` + M31 offline) |
| 32-bit `-m32` `host_ldrtest`, `host_ldrfuzz` (`20,000` ops) & `host_pe32test` | Fast Gate, Nightly, RC | `ci.yml` / `nightly.yml` `-m32` step | Shared + PE32 (`-m32`, `B4`) | **PASS** (Run #94 `8853b08`; offline sandbox lacks 32-bit multilib) |
| M31 reuse controls, ReactOS pin, license & M29 sentinel check | Fast Gate, Nightly, RC | `python3 -B tools/verify_m31_reuse_controls.py --self-test && --repo-root .` | Policy / Repo | **PASS** (M31 offline: `8/8` self-test + `active=5, candidates=12, imported=0, sentinel=OK`; live CI pending push) |
| M31-T04 clean double-build reproducibility check | Nightly, RC | `make ARCH=amd64 clean && make ARCH=amd64 build/amd64/apex_krnl64.elf` (×2, SHA-256) | AMD64 | **PASS** (M31 offline: identical `386,672 B`, `b6868ea5ad83...`; live nightly pending push) |
| Pinned unmodified upstream utility fetch (`xxd`, `zlib v1.3.2`, `md4c v0.6.0`) | Fast Gate, Nightly, RC | `bash tools/fetch_m16_xxd.sh && bash tools/fetch_m27_utils.sh` | AMD64 + Host Oracle | **PASS** (Run #94 `8853b08`, SHA-256 verified) |
| `make ARCH=amd64 RELAY=1` kernel build | Fast Gate, Nightly | `make ARCH=amd64 RELAY=1` | AMD64 | **PASS** (Run #94 `8853b08`) |
| `make ARCH=amd64 all` + `check_pe64_imports.py` (`15` images, `648` imports) | Fast Gate, Nightly, RC | `make ARCH=amd64 all` | AMD64 | **PASS** (Run #94 `8853b08`; offline kernel `386,672 B` PASS) |
| `make ARCH=i386` build-only smoke | Fast Gate, Nightly, RC | `make ARCH=i386` | Deprecated i386 | **PASS** (Run #94 `8853b08`; offline kernel `303,056 B` PASS) |
| AMD64 boot + M1–M19 security, `XXD`, `EXTM17`–`EXTM19`, `EXTM24`, `EXTM25`, `EXTM27` + Boot 2 + `fsck.fat`/`mcopy` | Fast Gate | `ci.yml` AMD64 boot step + `verify_qemu_log.sh` | AMD64 | **PASS** (Run #94 `8853b08`) |
| M20 headless QMP GUI (`EXTM20.EXE`) | Fast Gate | `tools/run_m20_qmp.py` + `--m20` | AMD64 | **PASS** (Run #94 `8853b08`, artifact `74.8 KB`) |
| M21/M22 hardened integrated workflow (`EXTM21.EXE`, `3x` fresh disks) | Fast Gate | `tools/run_m21_qmp.py` + `--m21` | AMD64 | **PASS** (Run #94 `8853b08`, artifact `116 KB`) |
| M23 headless QMP multi-window GUI routing (`EXTM23.EXE`, `7` PPMs) | Fast Gate | `tools/run_m23_qmp.py` + `--m23` | AMD64 | **PASS** (Run #94 `8853b08`, artifact `180 KB`) |
| M24 blocking sync & stdio redirection (`EXTM24.EXE`, `EXTM24C.EXE`) | Fast Gate | `verify_qemu_log.sh --m24` | AMD64 | **PASS** (Run #94 `8853b08`) |
| M25 FAT32 namespace & file ops (Boot 1+2, `mcopy` oracle) | Fast Gate | `verify_qemu_log.sh --m25` | AMD64 | **PASS** (Run #94 `8853b08`) |
| M26 bitmap GUI & pure Ring 3 controls (`EXTM26.EXE`, `7` PPMs) | Fast Gate | `tools/run_m26_qmp.py` + `--m26` | AMD64 | **PASS** (Run #94 `8853b08`, artifact `177 KB`) |
| M27 third-party utilities & host `gcc` oracle (`11/11` parity) | Fast Gate | `tools/verify_m27_oracles.py` + `--m27` | AMD64 + Host Oracle | **PASS** (Run #94 `8853b08`) |
| M28 dual-boot desktop **APEX DOC STUDIO** workflow (`EXTM28.EXE`, `12` PPMs) | Fast Gate | `tools/run_m28_qmp.py` + `--m28` | AMD64 + Host Oracle | **PASS** (Run #94 `8853b08`, artifact `439 KB`) |
| M29 dual-boot negative-path & lifecycle hardening (`EXTM29`/`EXTM29L`, sentinel `978576E4`) | Fast Gate | `tools/run_m29_hardening.py` + `--m29` | AMD64 + Host Oracle | **PASS** (Run #94 `8853b08`, artifact `7.64 KB`) |
| M30 / M30.1 exact-media bundle & 4-boot space-path qualification (incl. key combos, context menu, Clock) | Fast Gate, Nightly, RC | `tools/build_release_bundle.py` + `tools/run_m30_qualification.py` + `--m30` | AMD64 + Host Oracle | **PASS** (Run #94 `8853b08`, `23s`, `11.5 MB` bundle + `458 KB` qual artifacts) |
| `qemu-system-i386` 3-boot verification (`pentium3,+nx`, fallback, `pentium` halt) | Manual dispatch only | `ci.yml` (`verify_i386_freeze_tag=true`) | Deprecated i386 | **SKIPPED** on push/PR (last live **PASS**: Run #69 `42b154e`) |
| Frozen i386 tag reproduction script | Manual dispatch / local | `tools/verify_i386_freeze.sh i386-freeze-v0.2.38c` | Frozen i386 tag | **PASS** (Run #69 `42b154e`; `M30-T03` archive verified live) |

## 4. Hardened Negative Self-Test Inventory (`262/262`)

| Suite | Command | Automatic on `main`? | Mode | Mutations Rejected |
| :--- | :--- | :--- | :--- | ---: |
| AMD64 boot/security log verifier | `tools/verify_qemu_log.sh --self-test <log>` | Yes | Log-fed | `18/18` |
| M20 GUI log verifier | `tools/verify_qemu_log.sh --m20-self-test <log>` | Yes | Log-fed | `5/5` |
| M20 QMP PPM verifier | `tools/run_m20_qmp.py --self-test` | Yes | Standalone | `6/6` |
| M21/M22 integrated workflow log verifier | `tools/verify_qemu_log.sh --m21-self-test <log>` | Yes | Log-fed | `8/8` |
| M21/M22 integrated QMP PPM verifier | `tools/run_m21_qmp.py --self-test` | Yes | Standalone | `8/8` |
| M23 multi-window input/routing log verifier | `tools/verify_qemu_log.sh --m23-self-test` | Yes | Standalone | `7/7` |
| M23 multi-window QMP PPM verifier | `tools/run_m23_qmp.py --self-test` | Yes | Standalone | `8/8` |
| M24 blocking sync & redirection log verifier | `tools/verify_qemu_log.sh --m24-self-test` | Yes | Standalone | `8/8` |
| M25 FAT32 namespace & CRT file ops log verifier | `tools/verify_qemu_log.sh --m25-self-test` | Yes | Standalone | `10/10` |
| M26 bitmap GUI & child controls log verifier | `tools/verify_qemu_log.sh --m26-self-test` | Yes | Standalone | `8/8` |
| M26 bitmap GUI & child controls QMP PPM verifier | `tools/run_m26_qmp.py --self-test` | Yes | Standalone | `8/8` |
| M27 third-party utilities log verifier | `tools/verify_qemu_log.sh --m27-self-test` | Yes | Standalone | `10/10` |
| M27 host `gcc` oracle verifier | `tools/verify_m27_oracles.py --self-test` | Yes | Standalone | `6/6` |
| M28 desktop workflow log verifier | `tools/verify_qemu_log.sh --m28-self-test` | Yes | Standalone | `10/10` |
| M28 desktop workflow QMP PPM & oracle verifier | `tools/run_m28_qmp.py --self-test` | Yes | Standalone | `10/10` |
| M29 release hardening log verifier | `tools/verify_qemu_log.sh --m29-self-test` | Yes | Standalone | `10/10` |
| M29 sentinel & temp-cleanup oracle verifier | `tools/run_m29_hardening.py --self-test` | Yes | Standalone | `6/6` |
| M30 VM bundle, space-path & launcher safety verifier | `tools/build_release_bundle.py --self-test` | Yes | Standalone | `9/9` |
| M30 exact-media qualification oracle verifier | `tools/run_m30_qualification.py --self-test` | Yes | Standalone | `6/6` |
| M30/M30.1 release/missing/diag 4-boot log verifier | `tools/verify_qemu_log.sh --m30-self-test` | Yes | Standalone / Log-fed | `12/12` |
| **M31 reuse controls, license & sentinel verifier** | `tools/verify_m31_reuse_controls.py --self-test` | **Yes** | Standalone | **`8/8`** |
| **M32 driver foundation & ReactOS `null.c` verifier** | `tools/verify_qemu_log.sh --m32-self-test` | **Yes** | Standalone | **`6/6`** |
| **M33 GDI/USER & software display verifier** | `tools/verify_qemu_log.sh --m33-self-test` | **Yes** | Standalone | **`6/6`** |
| **M34 storage & writable `ext2` (`> 4 GiB`) verifier** | `tools/verify_qemu_log.sh --m34-self-test` | **Yes** | Standalone | **`6/6`** |
| **M35 runtime, loader & config contracts verifier** | `tools/verify_qemu_log.sh --m35-self-test` | **Yes** | Standalone | **`6/6`** |
| **M36 network driver & application sockets verifier** | `tools/verify_qemu_log.sh --m36-self-test` | **Yes** | Standalone | **`6/6`** |
| **M37 full-duplex AC'97 audio & PCM mixer verifier** | `tools/verify_qemu_log.sh --m37-self-test` | **Yes** | Standalone | **`6/6`** |
| i386 PAE+NX log verifier | `tools/verify_qemu_log.sh --i386-self-test <log>` | Manual `workflow_dispatch` / freeze script | Log-fed | `4/4` |
| i386 CPU fallback log verifier | `tools/verify_qemu_log.sh --i386-fallbacks-self-test <log>` | Manual `workflow_dispatch` / freeze script | Log-fed | `5/5` |
| M40 exFAT Volume & Safety Gate *(shelved/removed `2026-12-13` UTC in favor of future `ext3`; replaced by `check_exfat_removed` in M43 audit)* | `tools/verify_m43_release_audit.py` | Fast Gate | M43 | *(removed)* |
| M41 Installation Engine & Independent Boot (`--m41-self-test`) | `tools/verify_qemu_log.sh` | Fast Gate | M41 | `6/6` |
| M42 Graphical Installer & Integrated Acceptance (`--m42-self-test`) | `tools/verify_qemu_log.sh` | Fast Gate | M42 | `6/6` |
| M43 Hardening & Provenance Release Audit (`--self-test`) | `tools/verify_m43_release_audit.py` | Fast Gate + RC | M43 | `6/6` |
| **Subtotal automatic on every `main` push/PR** | | | | **`253/253`** |
| **Total negative mutations / self-tests in repository** | | | | **`262/262`** |

## 5. Historical M28 Reassessment & Criteria for Dropping Mainline `make ARCH=i386` (Option 3)

Across `5` consecutive post-freeze AMD64 milestones (`M23`–`M27`), `qemu-system-i386` consumed ~`56s` (`24.5%` of job runtime) and caught **`0`** shared-code defects. Moving it to manual `workflow_dispatch` in `v0.3.5-m28` reduced Run #87 job time to `3m 5s`.

Dropping the `make ARCH=i386` build-only requirement from ordinary push/PR CI (**Option 3**) is permitted **only after `v0.4.0`/`v0.4.1` tagging is settled** and **all five** criteria below are satisfied:

1. **Tag & preservation verified:** `v0.4.0` (or `v0.4.1`) is tagged against a green CI run, and the separate archival preservation repository (`SEASONINREVERSES/apex-os-i386`, rooted at `i386-freeze-v0.2.38c` / `42b154e`) is publicly accessible with clean-checkout build/reproduction verified (`M30-T03 PASS`).
2. **Concrete trigger on `main`:** Either an AMD64 architectural change (e.g., M32+ NT driver framework, SMP/APIC, AHCI/DMA, or PE32-on-AMD64 adapter work) requires non-trivial throwaway i386 kernel shims, **or** maintainers open a dedicated cleanup PR executing Bucket **B1** removal (`docs/I386_SHARED_CODE_AUDIT.md` §8).
3. **PE32 & `-m32` host validation MUST remain active (non-negotiable):** Removing `make ARCH=i386` **must NOT silently remove or disable**:
   - `host_pe32test` (64-bit ASan+UBSan and `-m32`) exercising `base/ntos/mm/pe.c` and `public/include/apex_pe.h`,
   - `host_ldrtest` (`64-bit` and `-m32`), or
   - `host_ldrfuzz` (`64-bit` ASan+UBSan and `-m32`, `20,000` ops each).
   Verify `gcc-multilib` remains installed in `ci.yml`, `nightly.yml`, and `release-candidate.yml` so `-m32` host checks stay mandatory.
4. **Separate reviewable PR:** Dropping `make ARCH=i386` (and any **B1** source removals) lands in its own dedicated PR separate from unrelated feature work, keeping `base/ntos/mm/pe.c`, `public/include/apex_pe.h`, `tools/host_pe32test.c`, `tools/mkpe32.py`, and `tools/verify_i386_freeze.sh` intact.
5. **Same-commit documentation update:** `README.md`, `docs/STATUS.md`, `docs/CI_POLICY.md`, and `docs/I386_SHARED_CODE_AUDIT.md` are updated in the same commit to state that `main` no longer builds `ARCH=i386`.
