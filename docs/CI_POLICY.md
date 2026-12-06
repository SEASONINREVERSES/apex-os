# Apex OS CI Verification & i386 Transition Policy (`v0.4.0`)

This policy governs `.github/workflows/ci.yml` for the **Milestone 29 / `v0.4.0` release transition**, where **AMD64 (`x86_64`)** is the sole actively developed kernel target and the standalone **i386 (`x86-32`)** kernel is formally **deprecated** and preserved separately from tag `i386-freeze-v0.2.38c` (`42b154ea93884e05ad7ede6e60aeb91dc2568467`).

- **Latest verified CI baseline:** **`v0.3.5-m28`** (commit `4421aa4`, [Run #87](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47623642065/job/146000082684) — **`26` passed, `2` skipped** (`qemu-system-i386` Step 10 + freeze-tag Step 25, both gated on `workflow_dispatch`), **`0` failed**; job `3m 5s`, workflow `3m 8s`, `6` uploaded artifacts: `m20` `74.8 KB`, `m21` `116 KB`, `m23` `180 KB`, `m26` `177 KB`, `m28` `438 KB`, `qemu-guest-logs` `7.8 KB`).
- **Prior verified baselines:** `v0.3.4-m27` (`eaffab9`, [Run #84](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47594243951/job/145907414005), `25/1/0`, `3m 53s` wf / `3m 49s` job), `v0.3.3-m26` (`37fbf62`, [Run #79](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47577476149/job/145853999553), `23/1/0`, `3m 50s` wf / `3m 47s` job), `v0.3.2-m25` (`2c5e846`, [Run #75](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47555551138/job/145784847620#step:41:1), `21/1/0`, `2m 58s`), `v0.3.1-m24` (`dd49763`, [Run #72](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47546778262/job/145757052359), `20/1/0`, `3m 15s`), `v0.3.0-m23` (`f64f32d`, [Run #71](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47539760515/job/145735136798), `19/1/0`, `3m 13s`), `v0.2.39-m22` (`f1b8414`, [Run #70](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47535333407)), and frozen i386 baseline `v0.2.38c` (`42b154e`, [Run #69](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47526285424/job/145693444952), `17/17` steps, `2m 57s`).
- **Verified M29 RC1 CI run (`v0.4.0-rc1`, commit `1a9725d`):** [Run #91](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47635646610) ([job](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47635646610/job/146038055725)) — **`28` passed, `2` skipped, `0` failed** (`3m 35s` job / `3m 40s` workflow, `7` artifacts).
- **Verified M30 `v0.4.0` CI runs:** [Run #92](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47649768873) (`ebf019b`, `31/2/0`, `3m 46s` job) and [Run #93](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47656629110) (`26a8cb7`, `31/2/0`, `3m 47s` job / `3m 51s` wf, `9` artifacts incl. `11.5 MB` `m30-release-bundle`).
- **M30.1 (`v0.4.1` untagged — planned roadmap deviation):** Pending push. Extends Boot 1 QMP qualification with right-click context menu → Clock app → `Alt+F4`, `Alt+Tab`, `Win`/`Ctrl+Esc`, `Ctrl+Alt+Del` → `Esc`, and Boot 4 `clock` serial command, plus `12/12` M30/M30.1 log mutations. Wholesale CI tier restructuring remains deferred to **Milestone 31**.

## 1. M29 / `v0.4.0` Policy Matrix (Matches `.github/workflows/ci.yml`)

| Area | M29 / `v0.4.0` Policy | Enforcement in `.github/workflows/ci.yml` |
| :--- | :--- | :--- |
| AMD64 builds and release-critical tests (M1–M29) | **Required** (zero `continue-on-error`) | Every push and pull request |
| `make ARCH=i386` (build-only smoke) | **Retained through `v0.4.0` release** | Every push and pull request (`~5s`) |
| Relevant PE32 and `-m32` host tests (`host_pe32test`, `host_ldrtest`, `host_ldrfuzz`) | **Required independently of the i386 kernel** | Every push and pull request inside `make host-check` |
| Automatic `qemu-system-i386` boots | **Retired** from ordinary push/PR CI | Manual `workflow_dispatch` (`verify_i386_freeze_tag: true`) only |
| Frozen i386 reproduction | **Preserved** manual procedure (`tools/verify_i386_freeze.sh`) + archival export (`tools/export_i386_preservation_repo.sh`) | Manual `workflow_dispatch` or local Ubuntu x86_64 run |

> **Mandatory Disclosure (`v0.4.0`, Option 2 — Build-Only i386 Smoke on `main`):**
> Current `main` is compile-checked (`make ARCH=i386`) and `-m32` host-tested (`host_ldrtest`/`host_ldrfuzz` `20,000` ops + `host_pe32test`) on every push and PR, **but current `main` is not automatically booted on `qemu-system-i386`**. The standalone i386 kernel is officially **deprecated**. **`i386-freeze-v0.2.38c` (`42b154e`, [CI Run #69](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47526285424/job/145693444952)) is the last verified boot baseline for i386.** Zero i386 source files have been deleted in `v0.4.0-rc1`.

## 2. Complete CI Check Classification

| Check / Step | Arch Scope | Shared-Code / PE32 Value | Required on `main`? |
| :--- | :--- | :--- | :--- |
| `make host-check` (`tjfutil`, `sehtest`, `apextest`, `ldrtest`, `k32test`, `w32test`, `compat15d`, `stage_compat_runtime.py`) | Shared / Host 64-bit | **High** (`cmlib`, `tjflib`, `ldr`, `seh`, `k32`, `win32`) | **Yes (Release-critical)** |
| 64-bit ASan+UBSan `host_ldrfuzz` (`20,000` ops) & `host_pe32test` (`base/ntos/mm/pe.c`) | Shared + PE32 (`B3`/`B4`) | **High** (memory safety & W^X PE32 checks) | **Yes (Release-critical, independent of i386 kernel)** |
| 32-bit `-m32` `host_ldrtest`, `host_ldrfuzz` (`20,000` ops) & `host_pe32test` | Shared + PE32 (`-m32`, `B4`) | **High** (`size_t`/32-bit truncation & PE32 loader) | **Yes (Required independently of i386 kernel)** |
| `tools/fetch_m16_xxd.sh` & `tools/fetch_m27_utils.sh` (SHA-256 verified pinned upstream `xxd`, `zlib v1.3.2`, `md4c v0.6.0`) | AMD64 + Host Oracle | Low | **Yes (Release-critical)** |
| `make ARCH=amd64 RELAY=1` | AMD64 | High | **Yes (Release-critical)** |
| `make ARCH=amd64` (release + `4` PE32+ DLLs + external MinGW-w64 targets incl. `EXTM23`–`EXTM29`, `EXTM29L`, `XXD`/`MINIGZIP`/`MD2HTML`, `check_pe64_imports.py` **`15` images**) | AMD64 | High | **Yes (Release-critical)** |
| `make ARCH=i386` (kernel + `NATIVE.EXE` + hive + disk/TJF images) | Deprecated i386 | Medium (header/prototype drift in `39` shared C files) | **Yes (Build-only smoke through `v0.4.0`)** |
| `qemu-system-x86_64` boot + M1–M19 security, `XXD.EXE`, `EXTM17`–`EXTM19` + `EXTM24` + `EXTM25` + `EXTM27` + Boot 2 persistence + `fsck.fat`/`mcopy` + `18/18` boot log self-test | AMD64 | **High** | **Yes (Release-critical)** |
| `qemu-system-i386` 3-boot verification (`pentium3,+nx`, `pentium3` fallback, `pentium` no-PAE halt + `4/4` & `5/5` self-tests) | Deprecated i386 | Low (`0` shared defects caught across M23–M27) | **No — manual `workflow_dispatch` only** |
| Milestone 20 headless QMP GUI (`EXTM20.EXE`, `6/6` PPM + `5/5` log self-test) | AMD64 | High | **Yes (Release-critical)** |
| Milestone 21/22 hardened integrated workflow (`EXTM21.EXE` + `XXD.EXE`, `3x` fresh disks, `8/8` PPM + `8/8` log self-test) | AMD64 | **High** | **Yes (Release-critical)** |
| Milestone 23 headless QMP multi-window GUI routing (`EXTM23.EXE`, `7` PPMs, `8/8` PPM + `7/7` log self-test) | AMD64 | **High** | **Yes (Release-critical)** |
| Milestone 24 blocking sync & stdio redirection (`--m24` + `--m24-self-test` `8/8`) | AMD64 | **High** | **Yes (Release-critical)** |
| Milestone 25 FAT32 namespace & file ops (`--m25` Boot 1+2, `--m25-self-test` `10/10`, `mcopy` oracle) | AMD64 | **High** | **Yes (Release-critical)** |
| Milestone 26 headless QMP bitmap GUI & pure Ring 3 controls (`EXTM26.EXE`, `7` PPMs, `8/8` PPM + `8/8` log self-test) | AMD64 | **High** | **Yes (Release-critical)** |
| Milestone 27 third-party utilities & host `gcc` oracle (`--m27`, `--m27-self-test` `10/10`, `verify_m27_oracles.py` `6/6` + `11/11` parity) | AMD64 + Host Oracle | **High** | **Yes (Release-critical)** |
| Milestone 28 dual-boot QMP desktop external app workflow (`EXTM28.EXE` **APEX DOC STUDIO** from Start menu, `12` PPMs, `fsck.fat -n`, host `gcc` oracles, `10/10` QMP/oracle + `10/10` log self-tests — **v0.4.0 integrated acceptance gate**) | AMD64 + Host Oracle | **High** | **Yes (Release-critical, verified Run #87)** |
| **Milestone 29 dual-boot negative-path & lifecycle hardening (`tools/run_m29_hardening.py` `EXTM29.EXE` + `EXTM29L.EXE`, `fsck.fat -n`, sentinel oracle, `6/6` oracle + `10/10` log self-tests)** | AMD64 + Host Oracle | **High** (`arch64.c`, `kernel32_pe64.c`, `user32_pe64.c`, `fat32.c`, `win32k.c`) | **Yes (Release-critical, added in `v0.4.0-rc1`)** |
| Manual `workflow_dispatch`: `tools/verify_i386_freeze.sh i386-freeze-v0.2.38c` | Frozen i386 tag | None (reproduces `42b154e`) | **Optional (on-demand)** |

## 3. Hardened Negative Self-Test Inventory (`v0.4.0-rc1`)

| Suite | Command | Automatic on `main`? | Mutations Rejected |
| :--- | :--- | :--- | ---: |
| AMD64 boot/security log verifier | `tools/verify_qemu_log.sh --self-test` | Yes | `18/18` |
| M20 GUI log verifier | `tools/verify_qemu_log.sh --m20-self-test` | Yes | `5/5` |
| M20 QMP PPM verifier | `tools/run_m20_qmp.py --self-test` | Yes | `6/6` |
| M21/M22 integrated workflow log verifier | `tools/verify_qemu_log.sh --m21-self-test` | Yes | `8/8` |
| M21/M22 integrated QMP PPM verifier | `tools/run_m21_qmp.py --self-test` | Yes | `8/8` |
| M23 multi-window input/routing log verifier | `tools/verify_qemu_log.sh --m23-self-test` | Yes | `7/7` |
| M23 multi-window QMP PPM verifier | `tools/run_m23_qmp.py --self-test` | Yes | `8/8` |
| M24 blocking sync & redirection log verifier | `tools/verify_qemu_log.sh --m24-self-test` | Yes | `8/8` |
| M25 FAT32 namespace & CRT file ops log verifier | `tools/verify_qemu_log.sh --m25-self-test` | Yes | `10/10` |
| M26 bitmap GUI & child controls log verifier | `tools/verify_qemu_log.sh --m26-self-test` | Yes | `8/8` |
| M26 bitmap GUI & child controls QMP PPM verifier | `tools/run_m26_qmp.py --self-test` | Yes | `8/8` |
| M27 third-party utilities log verifier | `tools/verify_qemu_log.sh --m27-self-test` | Yes | `10/10` |
| M27 host `gcc` oracle verifier | `tools/verify_m27_oracles.py --self-test` | Yes | `6/6` |
| M28 desktop workflow log verifier | `tools/verify_qemu_log.sh --m28-self-test` | Yes | `10/10` |
| M28 desktop workflow QMP PPM & oracle verifier | `tools/run_m28_qmp.py --self-test` | Yes | `10/10` |
| **M29 release hardening log verifier** | `tools/verify_qemu_log.sh --m29-self-test` | **Yes** | **`10/10`** |
| **M29 sentinel & temp-cleanup oracle verifier** | `tools/run_m29_hardening.py --self-test` | **Yes** | **`6/6`** |
| **M30 VM bundle, space-path & launcher safety verifier** | `tools/build_release_bundle.py --self-test` | **Yes** | **`9/9`** |
| **M30 exact-media qualification oracle verifier** | `tools/run_m30_qualification.py --self-test` | **Yes** | **`6/6`** |
| **M30/M30.1 release/missing/diag 4-boot log verifier** | `tools/verify_qemu_log.sh --m30-self-test` | **Yes** | **`12/12`** |
| i386 PAE+NX log verifier | `tools/verify_qemu_log.sh --i386-self-test` | Manual `workflow_dispatch` / freeze script | `4/4` |
| i386 CPU fallback log verifier | `tools/verify_qemu_log.sh --i386-fallbacks-self-test` | Manual `workflow_dispatch` / freeze script | `5/5` |
| **Subtotal automatic on every `main` push/PR** | | | **`173/173`** |
| **Total negative mutations / self-tests in repository** | | | **`182/182`** |

## 4. Historical M28 Reassessment Record (`qemu-system-i386` Retirement)

Across `5` consecutive post-freeze AMD64 milestones (`M23` `f64f32d` Run #71, `M24` `dd49763` Run #72, `M25` `2c5e846` Run #75, `M26` `37fbf62` Run #79, `M27` `eaffab9` Run #84), `qemu-system-i386` consumed ~`56s` (`24.5%` of job runtime) and caught **`0`** shared-code defects. Moving it to manual `workflow_dispatch` in `v0.3.5-m28` reduced total Run #87 job time to **`3m 5s`** while adding the dual-boot M28 desktop workflow gate (`438 KB` artifact).

## 5. Post-`v0.4.0` Criteria for Dropping Mainline `make ARCH=i386`

Dropping the `make ARCH=i386` build-only requirement from ordinary push/PR CI (**Option 3**) is permitted **only after `v0.4.0` is tagged** and **all five** criteria below are satisfied:

1. **Tag & preservation verified:** `v0.4.0` is tagged against a green CI run, and the separate archival preservation repository (`SEASONINREVERSES/apex-os-i386`, rooted at `i386-freeze-v0.2.38c` / `42b154e`) is publicly accessible with its clean-checkout build/reproduction documented and verified.
2. **Concrete trigger on `main`:** Either an AMD64 architectural change (e.g., SMP/APIC, AHCI/DMA, 64-bit-only driver refactor, or PE32-on-AMD64 adapter work) requires non-trivial throwaway i386 kernel shims, **or** maintainers open a dedicated post-`v0.4.0` cleanup PR executing Bucket **B1** removal (`docs/I386_SHARED_CODE_AUDIT.md` §8).
3. **PE32 & `-m32` host validation MUST remain active (non-negotiable):** Removing `make ARCH=i386` **must NOT silently remove or disable**:
   - `host_pe32test` (64-bit ASan+UBSan and `-m32`) exercising `base/ntos/mm/pe.c` and `public/include/apex_pe.h`,
   - `host_ldrtest` (`64-bit` and `-m32`), or
   - `host_ldrfuzz` (`64-bit` ASan+UBSan and `-m32`, `20,000` ops each).
   Verify `gcc-multilib` remains installed in `.github/workflows/ci.yml` so `-m32` host checks stay mandatory!
4. **Separate reviewable PR:** Dropping `make ARCH=i386` (and any **B1** source removals) lands in its own dedicated PR separate from unrelated feature work, keeping `base/ntos/mm/pe.c`, `public/include/apex_pe.h`, `tools/host_pe32test.c`, `tools/mkpe32.py`, and `tools/verify_i386_freeze.sh` intact.
5. **Same-commit documentation update:** `README.md`, `docs/STATUS.md`, `docs/CI_POLICY.md`, and `docs/I386_SHARED_CODE_AUDIT.md` are updated in the same commit to state that `main` no longer builds `ARCH=i386`.
