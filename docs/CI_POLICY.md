# Apex OS / Ape X 3-Tier CI Verification & i386 Transition Policy (`M44` / `v0.4.5` Cycle)

This policy governs the **3-tier GitHub Actions CI architecture** established in **Milestone 31** and extended through **Milestone 44 (`v0.4.5` finalized — unpublished, designated artifact-producing commit `3f562b1`; `v0.5.0` deferred)**. It retains the **Option 2 i386 transition policy**, where **AMD64 (`x86_64`)** is the sole actively developed kernel target and the standalone **i386 (`x86-32`)** kernel is formally **deprecated** and preserved separately from tag `i386-freeze-v0.2.38c` (`42b154ea93884e05ad7ede6e60aeb91dc2568467`).

- **Designated `v0.4.5` Phase B RC & CI runs (`3f562b1`, branch `m44-release-readiness`, `VERSION=0.4.5`, `2026-12-13` UTC — accepted by GPT-6.2 Sol, `GO WITH OWNER-APPROVED LIMITATIONS`):**
  - **[RC Run #5](https://github.com/SEASONINREVERSES/apex-os/actions/runs/49166917593)** (`release-candidate.yml`, `expected_version=0.4.5`): **`20` passed, `0` skipped, `0` failed** API (`2m 34s` job / `2m 38s` wf; sole designated candidate bundle `rc-release-bundle-v0.4.5`, 4-way byte-identical kernel ELF `68a62d49...`, cached OpenPGP-verified GNU GRUB `2.14`, `M43_AUDIT` `0.4.5` `checksums=4`). *Failed predecessor:* `a43c44f` [RC Run #4](https://github.com/SEASONINREVERSES/apex-os/actions/runs/49163969297) (`13/6/1` API, step 12: `make clean` deleted `build/rc/` metadata; fixed in `3f562b1`).
  - **[CI Run #142](https://github.com/SEASONINREVERSES/apex-os/actions/runs/49166920501)** (`ci.yml`): **`53` passed, `2` skipped** (manual-dispatch i386 steps), **`0` failed** API (`6m 06s` job / `6m 11s` wf; `elf_phys_end=0x0067B204`, `c_scanned=85`, `exfat=SHELVED_REMOVED`, `15` PE32+ images / `649` imports, `HOST_M33TEST` `77/77`, `HOST_M41TEST` `61/61`, `HOST_M42TEST` `31/31`, `M44_QMP` 5/5, `M44_BOOT_E2E` 3-VM PASS, `M44-08` RTL8139 RX ring-wrap + `M44-09` playback-only AC'97 PASS; note `ci.yml` `m30-release-bundle` is **not** a substitute for RC Run #5's bundle). *Predecessor:* `a43c44f` [CI Run #141](https://github.com/SEASONINREVERSES/apex-os/actions/runs/49163966229) PASS (`53/2/0` API).
- **Latest Phase A pre-version CI run (`VERSION=0.4.1`, distinct from `0.4.5`):** **Commit 5b (`6b8a45c`)** — [CI Run #140](https://github.com/SEASONINREVERSES/apex-os/actions/runs/49162031099) PASS (`53/2/0` API, `5m 22s` job / `5m 27s` wf, `elf_phys_end=0x0067B204`, `c_scanned=85`, `exfat=SHELVED_REMOVED`; failed predecessor `0f4ca07` [CI Run #139](https://github.com/SEASONINREVERSES/apex-os/actions/runs/49119449204), `48/6/1` API on `ASSET_VER_RE`). Commit 4 (`8a54932`): [CI Run #138](https://github.com/SEASONINREVERSES/apex-os/actions/runs/49116186875) (`53/2/0` API, `elf_phys_end=0x0067A204`, `c_scanned=80`).
- **Preceding M44 Phase A runs (`m44-release-readiness`, `VERSION=0.4.1`):**
  - exFAT removal (`d17fef7`): [Run #135](https://github.com/SEASONINREVERSES/apex-os/actions/runs/49054998074) (`51/2/0` API / `47/2/0` wf, `elf_phys_end=0x00677204`, `exfat=SHELVED_REMOVED`).
  - Commit 3 (`b24e5ec`, M44-04 3-VM ISO-detached boot E2E): [Run #134](https://github.com/SEASONINREVERSES/apex-os/actions/runs/49052112228) (`52/2/0` API / `48/2/0` wf, `elf_phys_end=0x0067D204`).
  - Task D Checkpoint 1 (`6285ccd`, unmodified GNU GRUB `2.14` OpenPGP/stage/transplant): [Run #130](https://github.com/SEASONINREVERSES/apex-os/actions/runs/49045576810) (`50/2/0`).
  - Commit 2–2c (`572d9e0`, M44-06 interactive GUI installer QMP): [Run #124](https://github.com/SEASONINREVERSES/apex-os/actions/runs/48932607741) (`46/2/0`, `elf_phys_end=0x007351E4`).
  - Commit 1–1c (`c699440`, M44-03/05): [Run #121](https://github.com/SEASONINREVERSES/apex-os/actions/runs/48916094841) (`44/2/0`, `elf_phys_end=0x007311E4`).
- **Published GitHub pre-release baselines:**
  - **`v0.4.1`** (M30.1, annotated tag `a271b4af` → `8853b08`, published `2026-12-06T15:05:33Z`): [CI Run #94](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47659446191) ([job](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47659446191/job/146113366360), `31/2/0`, `3m 59s` job / `4m 4s` wf, `9` artifacts incl. `11.5 MB` `m30-release-bundle`).
  - **`v0.4.0`** (M30, annotated tag `f2110e7d` → `ebf019b`, published `2026-12-06T13:01:38Z`): [Run #92](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47649768873) (`31/2/0`); GUI flicker-fix candidate `26a8cb7`, [Run #93](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47656629110) (`31/2/0`).
  - **`i386-freeze-v0.2.38c`** (deprecated frozen i386 baseline, tag `1f68fac8` → `42b154e`): [Run #69](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47526285424/job/145693444952) (`17/17`, `2m 57s`).
- **Commit 5b & Phase B CI updates (`6b8a45c`, `a43c44f` → `3f562b1`):** Commit 5/5b (`0f4ca07` → `6b8a45c`, Run #140 PASS) added the `18 × 500 B` UDP 8 KiB RTL8139 RX ring-wrap check (`10/10` self-test), wired parameterized `tools/verify_m43_release_audit.py` (`--expected-version`, suffix-anchored `ASSET_VER_RE`, `apex_types.h`, `--require-elf`, `--release-notes`, `--checksums`; `10/10` self-test) in both `ci.yml` and `release-candidate.yml`, refreshed `Publish coverage summary`, and set negative mutation totals to **`295/295`** (**`286/286`** automatic + `9/9` manual i386 dispatch). Phase B (`a43c44f` → `3f562b1`) parameterized bundle/qualification scripts and `ci.yml` to read `VERSION`, wired cached OpenPGP-verified GNU GRUB `2.14` into `release-candidate.yml`, and preserved `build/rc/` metadata across `make clean`. Phase D (`2026-12-14` UTC) is doc-only and verified by normal `ci.yml` only (no RC rebuild).

## 1. Three-Tier CI Architecture (`M31` – `M44`)

> **Binding Rule:** **All milestones run the Fast Gate.** “Nightly” and “Release Candidate” identify additional coverage, **not** exemptions. Zero `continue-on-error` is permitted on any required gate. A skipped or blocked mandatory test does **not** count as passed.

| Tier | Workflow File | Triggers | Required Milestones | Purpose & Scope |
| :--- | :--- | :--- | :--- | :--- |
| **Tier 1 — Fast Gate** | `.github/workflows/ci.yml` | Every `push`, `pull_request`, and `workflow_dispatch` | **All (`M31`–`M44`)** | Full Stage-1 host tests, 64-bit ASan+UBSan (`host_m32test`–`host_m39test`, `host_m41test`, `host_m42test`, `host_ldrfuzz`, `host_pe32test`) & `-m32` loader/PE32 fuzzers, M31 reuse/license/sentinel verifier, parameterized `verify_m43_release_audit.py`, AMD64 `RELEASE` + `RELAY=1` builds, deprecated `ARCH=i386` build-only smoke, M1–M29 QEMU/QMP/oracle suites, M30.1 bundle + 4-boot qualification, M44 GRUB `2.14` Checkpoint 1, M44-06 GUI installer QMP, M44-04 3-VM ISO-detached boot E2E, M44-08/09 RTL8139 network (incl. RX ring-wrap) & playback-only AC'97 audio qual, and **`286/286`** automatic negative self-tests. |
| **Tier 2 — Nightly** | `.github/workflows/nightly.yml` | Daily schedule (`0 7 * * *` UTC) + manual `workflow_dispatch` | `M32`–`M44` (+ `M31-T04` double-build) | Toolchain version recording, M31 reuse verification, full host + ASan+UBSan + `-m32` suites, **`M31-T04` clean double-build SHA-256 reproducibility check** on `build/amd64/apex_krnl64.elf`, clean AMD64 + i386 builds, and 4-boot exact-media bundle qualification. |
| **Tier 3 — Release Candidate** | `.github/workflows/release-candidate.yml` | Manual `workflow_dispatch` (`expected_version` input) | **`M44` (`v0.4.5`)**, point releases, and future `v0.5.0` | Enforces `VERSION == expected_version`, M31 reuse gate, pre- and post-bundle parameterized `verify_m43_release_audit.py` (with `--expected-version`, `--require-elf`, `--release-notes`, and post-bundle `--checksums`), full host/sanitizer/`-m32` checks, cached OpenPGP-verified GNU GRUB `2.14` build/staging, clean double-build SHA-256 check (preserving `build/rc/` metadata across `make clean`), exact-media bundle generation, `sha256sum -c` verification, 4-boot space-path qualification, and RC artifact uploads. **Never auto-tags.** |

## 2. Active i386 Transition Policy (Option 2)

| Area | Active Policy | Enforcement |
| :--- | :--- | :--- |
| AMD64 builds and release-critical tests (`M1`–`M44`) | **Required** (zero `continue-on-error`) | Every push and pull request (`ci.yml`) |
| `make ARCH=i386` (build-only smoke) | **Retained through Option 2** (see §5 criteria) | Every push and pull request + `nightly.yml` + `release-candidate.yml` |
| PE32 and `-m32` host tests (`host_pe32test`, `host_ldrtest`, `host_ldrfuzz`) | **Required independently of the i386 kernel** | Every push/PR (`ci.yml`), `nightly.yml`, and `release-candidate.yml` |
| Automatic `qemu-system-i386` boots | **Retired** from ordinary push/PR CI | Manual `workflow_dispatch` (`verify_i386_freeze_tag: true`) only |
| Frozen i386 reproduction | **Preserved** (`tools/verify_i386_freeze.sh` + `SEASONINREVERSES/apex-os-i386`) | Manual `workflow_dispatch` or local Ubuntu `x86_64` run |

> **Mandatory Disclosure (Option 2 — Build-Only i386 Smoke):**
> Current branches are compile-checked (`make ARCH=i386`) and `-m32` host-tested (`host_ldrtest`/`host_ldrfuzz` `20,000` ops + `host_pe32test`) on every push and PR, **but are not automatically booted on `qemu-system-i386`**. The standalone i386 kernel is officially **deprecated**. **`i386-freeze-v0.2.38c` (`42b154e`, [CI Run #69](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47526285424/job/145693444952)) is the last verified boot baseline for i386.** Zero i386 source files have been deleted.

## 3. Complete Test & Check Registry (`M31-T03`, Updated for `M44`)

| Check / Suite | Tier | Execution Reference | Arch Scope | Recorded Result |
| :--- | :--- | :--- | :--- | :--- |
| Native Stage-1 host tests (`tjfutil`, `sehtest`, `apextest`, `ldrtest`, `k32test`, `w32test`, `compat15d`, `stage_compat_runtime.py`) | Fast Gate, Nightly, RC | `make host-check` | Shared / Host 64-bit | **PASS** (through Phase B Run #142 `3f562b1` & RC Run #5) |
| 64-bit ASan+UBSan `host_ldrfuzz` (`20,000` ops) & `host_pe32test` | Fast Gate, Nightly, RC | `ci.yml` / `nightly.yml` ASan step | Shared + PE32 (`B3`/`B4`) | **PASS** (through Run #142 & RC Run #5) |
| 32-bit `-m32` `host_ldrtest`, `host_ldrfuzz` (`20,000` ops) & `host_pe32test` | Fast Gate, Nightly, RC | `ci.yml` / `nightly.yml` `-m32` step | Shared + PE32 (`-m32`, `B4`) | **PASS** (through Run #142 & RC Run #5) |
| M31 reuse controls, ReactOS pin, license & M29 sentinel check | Fast Gate, Nightly, RC | `python3 -B tools/verify_m31_reuse_controls.py --self-test && --repo-root .` | Policy / Repo | **PASS** (`8/8` self-test; `active=6, candidates=12, imported_candidates=1, sentinel=OK`) |
| M31-T04 clean double-build reproducibility check | Nightly, RC | `make ARCH=amd64 clean && make ARCH=amd64 build/amd64/apex_krnl64.elf` (×2, SHA-256) | AMD64 | **PASS** at `3f562b1` RC Run #5 (`68a62d49...`, 4-way byte-identical kernel ELF; full ISO not claimed byte-identical — see `docs/M44_RELEASE_CLOSEOUT_REPORT.md` §5 Reproducibility Breakdown / Work Order §15) |
| Pinned unmodified upstream utility fetch (`xxd`, `zlib v1.3.2`, `md4c v0.6.0`) | Fast Gate, Nightly, RC | `bash tools/fetch_m16_xxd.sh && bash tools/fetch_m27_utils.sh` | AMD64 + Host Oracle | **PASS** (SHA-256 verified) |
| Task D Checkpoint 1: GNU GRUB `2.14` fetch, OpenPGP primary-key verify, stage build & decoy-halt transplant test | Fast Gate (+ fetch/verify/build in RC) | `tools/fetch_m44_grub.sh`, `tools/verify_m44_gpg.py`, `tools/build_m44_grub_stages.sh`, `tools/verify_m44_grub_transplant.py` | AMD64 / `i386-pc` | **PASS** (Runs #130–#142 & RC Run #5; `9/9` GPG + `6/6` transplant self-tests) |
| `make ARCH=amd64 RELAY=1` kernel build | Fast Gate, Nightly | `make ARCH=amd64 RELAY=1` | AMD64 | **PASS** (through Run #142) |
| `make ARCH=amd64 all` + `check_pe64_imports.py` (`15` images, `649` imports) | Fast Gate, Nightly, RC | `make ARCH=amd64 all` | AMD64 | **PASS** (Run #142 `3f562b1`: `15` images, `649` imports resolved cleanly) |
| `make ARCH=i386` build-only smoke | Fast Gate, Nightly, RC | `make ARCH=i386` | Deprecated i386 | **PASS** (through Run #142 & RC Run #5) |
| M1–M29 AMD64 QEMU, QMP, `fsck.fat`/`mcopy`, oracle & hardening suites | Fast Gate | `ci.yml` + `verify_qemu_log.sh` + `run_m20..m29` | AMD64 + Host Oracle | **PASS** (through Run #142) |
| M30 / M30.1 exact-media bundle & 4-boot space-path qualification | Fast Gate, Nightly, RC | `tools/build_release_bundle.py` + `tools/run_m30_qualification.py` + `--m30` | AMD64 + Host Oracle | **PASS** (through Run #142 & RC Run #5 at `0.4.5`) |
| M32–M37 subsystem host ASan+UBSan & guest self-test checks | Fast Gate | `host_m32test`–`host_m37test` + `verify_qemu_log.sh --m32`..`--m37` | AMD64 | **PASS** (through Run #142; `host_m33test` `77/77` `M33-T01`–`T13`) |
| M38–M39 internal prototype host ASan+UBSan & guest self-test checks | Fast Gate | `host_m38test`, `host_m39test` + `verify_qemu_log.sh --m38`/`--m39` | AMD64 (prototypes only) | **PASS** (through Run #142; not upstream Wine/Qt) |
| M40 exFAT suite | *(removed)* | *(deleted at `d17fef7`; replaced by `check_exfat_removed` in release audit)* | N/A | **REMOVED** (`exfat=SHELVED_REMOVED`) |
| M41 installation engine (`ext2`-only root) host + guest check | Fast Gate | `host_m41test` (`61/61`) + `verify_qemu_log.sh --m41` | AMD64 | **PASS** (Run #142 `3f562b1`: `61/61`) |
| M42 graphical installer (`ext2`-only Disk Select) host + guest check | Fast Gate | `host_m42test` (`31/31`) + `verify_qemu_log.sh --m42` | AMD64 | **PASS** (Run #142 `3f562b1`: `31/31`) |
| M44-06 interactive GUI installer QMP (5 scenarios / 16 PNGs) | Fast Gate | `python3 -B tools/run_m44_qmp.py` | AMD64 | **PASS** (Runs #124–#142; `3f562b1` 5/5 scenarios, `6/6` self-test) |
| M44-04 independent 3-VM ISO-detached boot E2E (5 PNGs, 5/5 M28 SHA-256 parity, `fsck.fat`/`e2fsck`) | Fast Gate | `python3 -B tools/run_m44_boot_e2e.py` | AMD64 | **PASS** (Runs #134–#142; `3f562b1` 3-VM PASS, `4/4` self-test) |
| M44-08/09 isolated-peer QEMU RTL8139 network (incl. `18 × 500 B` UDP RX ring-wrap) & playback-only Intel ICH AC'97 audio WAV/DFT qual (5 QEMU/QMP runs) | Fast Gate | `python3 -B tools/run_m44_net_audio_qual.py` | AMD64 | **PASS** (Phase B `0.4.5` [Run #142](https://github.com/SEASONINREVERSES/apex-os/actions/runs/49166920501) `3f562b1`: RX ring-wrap `status=OK`, `31 TX / 26 RX`, AC'97 playback-only WAV/mute PASS; Phase A `0.4.1` [Run #140](https://github.com/SEASONINREVERSES/apex-os/actions/runs/49162031099) `6b8a45c`; `10/10` self-test) |
| M43 / M44-11 parameterized release hardening, provenance, ELF `< 0x00800000`, `exfat=SHELVED_REMOVED`, release notes & checksums audit | Fast Gate, RC | `python3 -B tools/verify_m43_release_audit.py --expected-version <ver> --require-elf --elf <elf> --release-notes <md> --checksums <sums>` | Policy / AMD64 | **PASS** (Phase B `0.4.5` [RC Run #5](https://github.com/SEASONINREVERSES/apex-os/actions/runs/49166917593) & [CI Run #142](https://github.com/SEASONINREVERSES/apex-os/actions/runs/49166920501) `3f562b1`: `10/10` self-test, `checksums=4`; Phase A `0.4.1` [Run #140](https://github.com/SEASONINREVERSES/apex-os/actions/runs/49162031099) `6b8a45c`, failed predecessor `0f4ca07` [Run #139](https://github.com/SEASONINREVERSES/apex-os/actions/runs/49119449204)) |
| `qemu-system-i386` 3-boot verification (`pentium3,+nx`, fallback, `pentium` halt) | Manual dispatch only | `ci.yml` (`verify_i386_freeze_tag=true`) | Deprecated i386 | **SKIPPED** on push/PR (last live **PASS**: Run #69 `42b154e`) |
| Frozen i386 tag reproduction script | Manual dispatch / local | `tools/verify_i386_freeze.sh i386-freeze-v0.2.38c` | Frozen i386 tag | **PASS** (Run #69 `42b154e`; `M30-T03` archive verified live) |

## 4. Hardened Negative Self-Test Inventory (`295/295`)

| Suite | Command | Automatic on push/PR? | Mode | Mutations Rejected |
| :--- | :--- | :--- | :--- | ---: |
| AMD64 boot/security log verifier | `tools/verify_qemu_log.sh --self-test <log>` | Yes | Log-fed | `18/18` |
| M20 GUI log verifier | `tools/verify_qemu_log.sh --m20-self-test <log>` | Yes | Log-fed | `5/5` |
| M20 QMP PPM verifier | `tools/run_m20_qmp.py --self-test` | Yes | Standalone | `6/6` |
| M21/M22 integrated workflow log verifier | `tools/verify_qemu_log.sh --m21-self-test <log>` | Yes | Log-fed | `8/8` |
| M21/M22 integrated QMP PPM verifier | `tools/run_m21_qmp.py --self-test` | Yes | Standalone | `8/8` |
| M23 multi-window input/routing log verifier | `tools/verify_qemu_log.sh --m23-self-test <log>` | Yes | Standalone | `7/7` |
| M23 multi-window QMP PPM verifier | `tools/run_m23_qmp.py --self-test` | Yes | Standalone | `8/8` |
| M24 blocking sync & redirection log verifier | `tools/verify_qemu_log.sh --m24-self-test <log>` | Yes | Standalone | `8/8` |
| M25 FAT32 namespace & CRT file ops log verifier | `tools/verify_qemu_log.sh --m25-self-test <log>` | Yes | Standalone | `10/10` |
| M26 bitmap GUI & child controls log verifier | `tools/verify_qemu_log.sh --m26-self-test <log>` | Yes | Standalone | `8/8` |
| M26 bitmap GUI & child controls QMP PPM verifier | `tools/run_m26_qmp.py --self-test` | Yes | Standalone | `8/8` |
| M27 third-party utilities log verifier | `tools/verify_qemu_log.sh --m27-self-test <log>` | Yes | Standalone | `10/10` |
| M27 host `gcc` oracle verifier | `tools/verify_m27_oracles.py --self-test` | Yes | Standalone | `6/6` |
| M28 desktop workflow log verifier | `tools/verify_qemu_log.sh --m28-self-test <log>` | Yes | Standalone | `10/10` |
| M28 desktop workflow QMP PPM & oracle verifier | `tools/run_m28_qmp.py --self-test` | Yes | Standalone | `10/10` |
| M29 release hardening log verifier | `tools/verify_qemu_log.sh --m29-self-test <log>` | Yes | Standalone | `10/10` |
| M29 sentinel & temp-cleanup oracle verifier | `tools/run_m29_hardening.py --self-test` | Yes | Standalone | `6/6` |
| M30 VM bundle, space-path & launcher safety verifier | `tools/build_release_bundle.py --self-test` | Yes | Standalone | `9/9` |
| M30 exact-media qualification oracle verifier | `tools/run_m30_qualification.py --self-test` | Yes | Standalone | `6/6` |
| M30/M30.1 release/missing/diag 4-boot log verifier | `tools/verify_qemu_log.sh --m30-self-test` | Yes | Standalone / Log-fed | `12/12` |
| M31 reuse controls, license & sentinel verifier | `tools/verify_m31_reuse_controls.py --self-test` | Yes | Standalone | `8/8` |
| M32 driver foundation & ReactOS `null.c` verifier | `tools/verify_qemu_log.sh --m32-self-test` | Yes | Standalone | `6/6` |
| M33 GDI/USER & software display verifier | `tools/verify_qemu_log.sh --m33-self-test` | Yes | Standalone | `6/6` |
| M34 storage & writable `ext2` verifier | `tools/verify_qemu_log.sh --m34-self-test` | Yes | Standalone | `6/6` |
| M35 runtime, loader & config contracts verifier | `tools/verify_qemu_log.sh --m35-self-test` | Yes | Standalone | `6/6` |
| M36 network driver & application sockets verifier | `tools/verify_qemu_log.sh --m36-self-test` | Yes | Standalone | `6/6` |
| M37 AC'97 audio & PCM mixer verifier | `tools/verify_qemu_log.sh --m37-self-test` | Yes | Standalone | `6/6` |
| M38 internal Wine-contract prototype verifier | `tools/verify_qemu_log.sh --m38-self-test` | Yes | Standalone | `6/6` |
| M39 internal frozen Qt-Widgets prototype verifier | `tools/verify_qemu_log.sh --m39-self-test` | Yes | Standalone | `6/6` |
| M40 exFAT verifier *(shelved/removed `2026-12-13` UTC; replaced by `check_exfat_removed`)* | *(removed)* | N/A | N/A | `0/0` |
| M41 installation engine (`ext2`-only root) verifier | `tools/verify_qemu_log.sh --m41-self-test` | Yes | Standalone | `6/6` |
| M42 graphical installer (`ext2`-only) verifier | `tools/verify_qemu_log.sh --m42-self-test` | Yes | Standalone | `6/6` |
| M43 / M44-11 parameterized release audit verifier | `tools/verify_m43_release_audit.py --self-test` | Yes (Fast Gate + RC) | Standalone | `10/10` |
| M44 GRUB `2.14` OpenPGP primary-key verifier *(invoked via `fetch_m44_grub.sh --self-test`)* | `tools/verify_m44_gpg.py --self-test` | Yes | Standalone | `9/9` |
| M44 GRUB `2.14` transplant & decoy-halt verifier | `tools/verify_m44_grub_transplant.py --self-test` | Yes | Standalone | `6/6` |
| M44-06 interactive GUI installer QMP verifier | `tools/run_m44_qmp.py --self-test` | Yes | Standalone | `6/6` |
| M44-04 independent 3-VM ISO-detached boot E2E verifier | `tools/run_m44_boot_e2e.py --self-test` | Yes | Standalone | `4/4` |
| M44-08/09 RTL8139 network (incl. RX ring-wrap) & playback-only AC'97 verifier | `tools/run_m44_net_audio_qual.py --self-test` | Yes | Standalone | `10/10` |
| **Subtotal automatic on every push/PR** | | | | **`286/286`** |
| i386 PAE+NX log verifier | `tools/verify_qemu_log.sh --i386-self-test <log>` | Manual `workflow_dispatch` / freeze script | Log-fed | `4/4` |
| i386 CPU fallback log verifier | `tools/verify_qemu_log.sh --i386-fallbacks-self-test <log>` | Manual `workflow_dispatch` / freeze script | Log-fed | `5/5` |
| **Total negative mutations / self-tests in repository** | | | | **`295/295`** |

*Note:* `tools/fetch_m44_grub.sh --self-test` wraps `tools/verify_m44_gpg.py --self-test` (`9/9`, counted once above); `bash -n` shell syntax checks are also run without incrementing the count.

## 5. Historical M28 Reassessment & Criteria for Dropping Mainline `make ARCH=i386` (Option 3)

Across `5` consecutive post-freeze AMD64 milestones (`M23`–`M27`), `qemu-system-i386` consumed ~`56s` (`24.5%` of job runtime) and caught **`0`** shared-code defects. Moving it to manual `workflow_dispatch` in `v0.3.5-m28` reduced Run #87 job time to `3m 5s`.

Both `v0.4.0` and `v0.4.1` are now published as GitHub pre-releases (criterion 1 satisfied); however, **Option 2 remains active through M44 with zero i386 source deletions**. Dropping the `make ARCH=i386` build-only requirement (**Option 3**) requires **all five** criteria below to be satisfied:

1. **Tag & preservation verified:** `v0.4.0` (`2026-12-06`) and `v0.4.1` (`2026-12-06`) are tagged/published against green CI runs, and the separate archival preservation repository (`SEASONINREVERSES/apex-os-i386`, rooted at `i386-freeze-v0.2.38c` / `42b154e`) is publicly accessible with clean-checkout build/reproduction verified (`M30-T03 PASS`).
2. **Concrete trigger on `main`:** Either an AMD64 architectural change requires non-trivial throwaway i386 kernel shims, **or** maintainers open a dedicated cleanup PR executing Bucket **B1** removal (`docs/I386_SHARED_CODE_AUDIT.md` §8).
3. **PE32 & `-m32` host validation MUST remain active (non-negotiable):** Removing `make ARCH=i386` **must NOT silently remove or disable** `host_pe32test` (64-bit ASan+UBSan and `-m32`), `host_ldrtest`, or `host_ldrfuzz` (`20,000` ops each). Verify `gcc-multilib` remains installed in `ci.yml`, `nightly.yml`, and `release-candidate.yml`.
4. **Separate reviewable PR:** Dropping `make ARCH=i386` (and any **B1** source removals) lands in its own dedicated PR separate from unrelated feature work, keeping `base/ntos/mm/pe.c`, `public/include/apex_pe.h`, `tools/host_pe32test.c`, `tools/mkpe32.py`, and `tools/verify_i386_freeze.sh` intact.
5. **Same-commit documentation update:** `README.md`, `docs/STATUS.md`, `docs/CI_POLICY.md`, and `docs/I386_SHARED_CODE_AUDIT.md` are updated in the same commit to state that `main` no longer builds `ARCH=i386`.
