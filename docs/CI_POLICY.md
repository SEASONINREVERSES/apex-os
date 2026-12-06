# Apex OS CI Verification & i386 Transition Policy (`v0.3.5-m28`)

This policy governs `.github/workflows/ci.yml` after declaring **AMD64 (`x86_64`)** the primary target, freezing **i386 (`x86-32`)** at tag `i386-freeze-v0.2.38c` (`42b154e`), and executing the scheduled **Milestone 28 i386 CI smoke reassessment checkpoint**.

- **Latest verified CI baseline:** `v0.3.4-m27` (commit `eaffab9`, [Run #84](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47594243951/job/145907414005) — `25` passed, `1` skipped optional manual-dispatch freeze-tag check, `0` failed; workflow `3m 53s`, job `3m 49s`, Step 21 M27 oracle verifier `6s`, `5` uploaded artifacts).
- **Prior verified baselines:** `v0.3.3-m26` (`37fbf62`, [Run #79](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47577476149/job/145853999553), `23/1/0`, `3m 50s` wf / `3m 47s` job), `v0.3.2-m25` (`2c5e846`, [Run #75](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47555551138/job/145784847620#step:41:1), `21/1/0`, `2m 58s`), `v0.3.1-m24` (`dd49763`, [Run #72](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47546778262/job/145757052359), `20/1/0`, `3m 15s`), `v0.3.0-m23` (`f64f32d`, [Run #71](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47539760515/job/145735136798), `19/1/0`, `3m 13s`), `v0.2.39-m22` (`f1b8414`, [Run #70](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47535333407)), and frozen i386 baseline `v0.2.38c` (`42b154e`, [Run #69](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47526285424/job/145693444952), `17/17` steps, `2m 57s`).

> **Mandatory Disclosure (`v0.3.5-m28`, Option 2 — Build-Only i386 Smoke on `main`):**
> Current `main` is still compile-checked (`make ARCH=i386`, `5s`) and `-m32` host-tested (`host_ldrtest`/`host_ldrfuzz` `20,000` ops + `host_pe32test`) on every push and PR, **but current `main` is no longer automatically booted on `qemu-system-i386` on `main`**. The `qemu-system-i386` 3-boot runtime step (`56s`) is gated behind manual `workflow_dispatch` (`verify_i386_freeze_tag: true`). **`i386-freeze-v0.2.38c` (`42b154e`, [CI Run #69](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47526285424/job/145693444952)) is the last verified boot baseline for i386.** Zero i386 source files have been deleted.

## 1. Active Policy

1. **AMD64 release-critical checks are strictly required.** No AMD64 build, boot, security, sync/redirection, filesystem, GUI, input-routing, bitmap/control, third-party utility oracle, desktop-launched external workflow, or integrated workflow check may use `continue-on-error` or silently ignore failures.
2. **i386 build-only smoke remains active on `main` (Option 2).** `make ARCH=i386` (`5s`) and `-m32` host tests (`host_ldrtest`/`host_ldrfuzz` `20,000` ops + `host_pe32test`) run on every push/PR to catch prototype/header drift and 32-bit truncation bugs in shared code. The `56s` `qemu-system-i386` 3-boot runtime check (`PAE+NX`, `PAE-no-NX`, `no-PAE` halt) is retired from automatic `main` push CI and retained on manual `workflow_dispatch` (`inputs.verify_i386_freeze_tag == true`).
3. **Frozen baseline reproduction is independently runnable.** `tools/verify_i386_freeze.sh` reproduces `i386-freeze-v0.2.38c` inside a clean detached git worktree and runs on GitHub Actions via `workflow_dispatch` (`verify_i386_freeze_tag: true`).

## 2. Complete CI Check Classification

| Check / Step | Arch Scope | Baseline Value | Shared-Code Regression Value | Required on `main`? | Reference Time (Run #84) |
| :--- | :--- | :--- | :--- | :--- | ---: |
| `make host-check` (`tjfutil`, `sehtest`, `apextest`, `ldrtest`, `k32test`, `w32test`, `compat15d`, `stage_compat_runtime.py`) | Shared / Host 64-bit | High | **High** (exercises shared `cmlib`, `tjflib`, `ldr`, `seh`, `k32`, `win32`) | **Yes (Release-critical)** | `6s` (Step 4) |
| 64-bit ASan+UBSan `host_ldrfuzz` (`20,000` ops) & `host_pe32test` | Shared / Host 64-bit | High | **High** (memory safety & overflow checks on `ldr.c`/`pe.c`) | **Yes (Release-critical)** | incl. in Step 4 |
| 32-bit `-m32` `host_ldrtest` & `host_ldrfuzz` (`20,000` ops) | Shared (`-m32`) | High | **High** (catches `size_t`/32-bit truncation in shared `ldr.c`) | **Yes (Retained under Option 2)** | incl. in Step 4 |
| 32-bit `-m32` `host_pe32test` (`base/ntos/mm/pe.c`) | i386 parser | High | Low (only `base/ntos/mm/pe.c`) | **Yes (Retained under Option 2)** | incl. in Step 4 |
| `bash tools/fetch_m16_xxd.sh` & `bash tools/fetch_m27_utils.sh` (SHA-256 verified pinned upstream `xxd`, `zlib v1.3.2`, `md4c v0.6.0`) | AMD64 + Host Oracle | High | Low | **Yes (Release-critical)** | `0s` cached (Step 5) |
| `make ARCH=amd64 RELAY=1` | AMD64 | High | High | **Yes (Release-critical)** | `20s` (Step 6) |
| `make ARCH=amd64` (release + PE32+ DLLs + external MinGW-w64 targets incl. `EXTM23`–`EXTM28`, `XXD.EXE`, `MINIGZIP.EXE`, `MD2HTML.EXE`, `check_pe64_imports.py` `13` images) | AMD64 | High | High | **Yes (Release-critical)** | `20s` (Step 7) |
| `make ARCH=i386` (kernel + `NATIVE.EXE` + hive + disk/TJF images) | i386 | High (on tag) | Medium (catches prototype/header drift in `39` shared C files) | **Yes (Build-only smoke, Option 2)** | `5s` (Step 8) |
| `qemu-system-x86_64` boot + M1–M19 security, `XXD.EXE` oracle, `EXTM17`–`EXTM19` + `EXTM24` + `EXTM25` + `EXTM27` + Boot 2 persistence + `fsck.fat`/`mcopy` + `18/18` boot log self-test | AMD64 | **Critical** | **High** | **Yes (Release-critical)** | `36s` (Step 9) |
| `qemu-system-i386` 3-boot verification (`pentium3,+nx`, `pentium3` fallback, `pentium` no-PAE halt + `4/4` & `5/5` self-tests) | i386 | High (on tag) | Low after M23–M27 (`0` shared defects caught) | **No — manual `workflow_dispatch` only (`verify_i386_freeze_tag: true`)** | `56s` saved (Step 10) |
| Milestone 20 headless QMP GUI (`EXTM20.EXE`, `6/6` PPM + `5/5` log self-test) | AMD64 | **Critical** | High | **Yes (Release-critical)** | `3s` (Step 11) |
| Milestone 21/22 hardened integrated workflow (`EXTM21.EXE` + `XXD.EXE`, **repeated `3x` on fresh disks**, `8/8` PPM + `8/8` log self-test) | AMD64 | **Critical** | **High** | **Yes (Release-critical)** | `16s` (Step 13) |
| Milestone 23 headless QMP multi-window GUI input & routing (`EXTM23.EXE`, `7` PPM screendumps, `8/8` PPM + `7/7` log self-test) | AMD64 | **Critical** | **High** (`ps2_input.c`, `win32k.c`, `arch64.c`, `USER32.DLL`) | **Yes (Release-critical)** | `4s` (Step 15) |
| Milestone 24 blocking sync & console redirection verifier (`verify_qemu_log.sh --m24` + `--m24-self-test`, `8/8` mutations) | AMD64 | **Critical** | **High** (`arch64.c`, `arch64_asm.S`, `KERNEL32.DLL`, `MSVCRT.DLL`) | **Yes (Release-critical)** | `1s` (Step 17) |
| Milestone 25 FAT32 namespace & file operations verifier (`verify_qemu_log.sh --m25` Boot 1 + Boot 2, `--m25-self-test` `10/10`, host `mcopy` oracle) | AMD64 | **Critical** | **High** (`fat32.c`, `arch64.c`, `KERNEL32.DLL`, `MSVCRT.DLL`) | **Yes (Release-critical)** | `0s` (Step 18) |
| Milestone 26 headless QMP bitmap GUI & pure Ring 3 child controls (`EXTM26.EXE`, `7` PPM screendumps, `8/8` PPM + `8/8` log self-test) | AMD64 | **Critical** | **High** (`font.c`, `win32k.c`, `ps2_input.c`, `arch64.c`, `USER32.DLL`, `GDI32.DLL`) | **Yes (Release-critical)** | `5s` (Step 19) |
| Milestone 27 third-party utilities & host `gcc` reference oracle verifier (`verify_qemu_log.sh --m27`, `--m27-self-test` `10/10`, `verify_m27_oracles.py` `6/6` + live `11/11` byte-for-byte parity) | AMD64 + Host Oracle | **Critical** | **High** (`msvcrt_pe64.c`, `hal64_bridge.c`, `arch64.c`, `fat32.c`, `KERNEL32.DLL`) | **Yes (Release-critical)** | `6s` (Step 21) |
| **Milestone 28 dual-boot QMP desktop-launched external app workflow (`EXTM28.EXE` from Start menu, `12` PPM screendumps, `fsck.fat -n`, host `gcc` oracles, `10/10` QMP/oracle + `10/10` log self-tests)** | AMD64 + Host Oracle | **Critical** | **High** (`shell/desktop.c`, `win32k.c`, `oobe_gui.c`, `main64.c`, `USER32.DLL`, `GDI32.DLL`, `KERNEL32.DLL`) | **Yes (Release-critical, added in `v0.3.5-m28`)** | Pending M28 CI run |
| Manual `workflow_dispatch`: `tools/verify_i386_freeze.sh i386-freeze-v0.2.38c` | Frozen i386 tag | **Authoritative tag verifier** | None (tests frozen commit `42b154e`) | **Optional (on-demand)** | ~`65s` when invoked |

## 3. Hardened Negative Self-Test Inventory (`v0.3.5-m28`)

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
| **M28 desktop workflow log verifier** | `tools/verify_qemu_log.sh --m28-self-test` | **Yes** | **`10/10`** |
| **M28 desktop workflow QMP PPM & oracle verifier** | `tools/run_m28_qmp.py --self-test` | **Yes** | **`10/10`** |
| i386 PAE+NX log verifier | `tools/verify_qemu_log.sh --i386-self-test` | Manual `workflow_dispatch` / freeze script | `4/4` |
| i386 CPU fallback log verifier | `tools/verify_qemu_log.sh --i386-fallbacks-self-test` | Manual `workflow_dispatch` / freeze script | `5/5` |
| **Subtotal automatic on every `main` push/PR** | | | **`130/130`** |
| **Total negative mutations in repository** | | | **`139/139`** |

## 4. Reassessment Record for `main` i386 Checks (Completed at Milestone 28)

At the scheduled **Milestone 28 (`v0.3.5`) checkpoint** (after `5` consecutive green AMD64 milestones post-M22):

| Milestone | Commit | CI Run | i386 Runtime Result | Shared-Code Defects Caught by `qemu-system-i386` | `qemu-system-i386` Step Time |
| :--- | :--- | :--- | :--- | ---: | ---: |
| **M23** (`v0.3.0-m23`) | `f64f32d` | [Run #71](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47539760515/job/145735136798) | PASS | `0` | ~`56s` |
| **M24** (`v0.3.1-m24`) | `dd49763` | [Run #72](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47546778262/job/145757052359) | PASS | `0` | ~`56s` |
| **M25** (`v0.3.2-m25`) | `2c5e846` | [Run #75](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47555551138/job/145784847620#step:41:1) | PASS | `0` | `56s` |
| **M26** (`v0.3.3-m26`) | `37fbf62` | [Run #79](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47577476149/job/145853999553) | PASS | `0` | ~`56s` |
| **M27** (`v0.3.4-m27`) | `eaffab9` | [Run #84](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47594243951/job/145907414005) | PASS | `0` | `56s` (`24.5%` of `229s` job) |

**Decision enacted in `v0.3.5-m28`: Option 2 — Build-only i386 smoke on `main`.**
- **Kept on every push/PR:** `make ARCH=i386` (`5s`) and `-m32` `host_ldrtest`/`host_ldrfuzz` (`20,000` ops) + `host_pe32test`.
- **Moved to manual `workflow_dispatch` (`verify_i386_freeze_tag == true`):** `Build Multiboot ISO and run QEMU i386 boot & protection-policy verification` (`56s` saved per run, offsetting the new dual-boot M28 QMP gate).
- **Retained unchanged:** All i386 source files (`0` deletions) and `tools/verify_i386_freeze.sh i386-freeze-v0.2.38c`.
- **Option 3 (future consideration):** Dropping `make ARCH=i386` from `main` CI may be considered after `v0.4.0` if an AMD64-only refactor breaks i386 compilation without revealing a shared-code defect, subject to the same-commit disclosure rule.
