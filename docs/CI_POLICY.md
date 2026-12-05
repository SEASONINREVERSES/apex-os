# Apex OS CI Verification & i386 Transition Policy (`v0.3.4-m27`)

This policy governs `.github/workflows/ci.yml` after declaring **AMD64 (`x86_64`)** the primary target and freezing **i386 (`x86-32`)** at tag `i386-freeze-v0.2.38c` (`42b154e`).

- **Latest verified CI baseline:** `v0.3.3-m26` (commit `37fbf62`, [Run #79](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47577476149/job/145853999553) — `23` passed, `1` skipped optional manual-dispatch freeze-tag check, `0` failed; workflow `3m 50s`, job `3m 47s`, Step 18 M26 QMP `6s`, `5` uploaded artifacts).
- **Prior verified baselines:** `v0.3.2-m25` (`2c5e846`, [Run #75](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47555551138/job/145784847620#step:41:1), `21/1/0`, `2m 58s`), `v0.3.1-m24` (`dd49763`, [Run #72](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47546778262/job/145757052359), `20/1/0`, `3m 15s`), `v0.3.0-m23` (`f64f32d`, [Run #71](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47539760515/job/145735136798), `19/1/0`, `3m 13s`), `v0.2.39-m22` (`f1b8414`, [Run #70](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47535333407)), and frozen i386 baseline `v0.2.38c` (`42b154e`, [Run #69](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47526285424/job/145693444952), `17/17` steps, `2m 57s`).

## 1. Active Policy

1. **AMD64 release-critical checks are strictly required.** No AMD64 build, boot, security, sync/redirection, filesystem, GUI, input-routing, bitmap/control, third-party utility oracle, or integrated workflow check may use `continue-on-error` or silently ignore failures.
2. **Temporary i386 smoke coverage remains active on `main`.** Existing i386 build, boot, PAE/NX, and CPU fallback checks stay enabled as **temporary smoke checks** on `main` until the mandatory **Milestone 28** reassessment checkpoint (after 5 AMD64 milestones).
3. **Frozen baseline reproduction is independently runnable.** `tools/verify_i386_freeze.sh` reproduces `i386-freeze-v0.2.38c` inside a clean detached git worktree and can be triggered on GitHub Actions via `workflow_dispatch` (`verify_i386_freeze_tag: true`).

## 2. Complete CI Check Classification

| Check / Step | Arch Scope | Baseline Value | Shared-Code Regression Value | Required on `main`? | Reference Time |
| :--- | :--- | :--- | :--- | :--- | ---: |
| `make host-check` (`tjfutil`, `sehtest`, `apextest`, `ldrtest`, `k32test`, `w32test`, `compat15d`, `stage_compat_runtime.py`) | Shared / Host 64-bit | High | **High** (exercises shared `cmlib`, `tjflib`, `ldr`, `seh`, `k32`, `win32`) | **Yes (Release-critical)** | `5s` (Run #75 Step 4) |
| 64-bit ASan+UBSan `host_ldrfuzz` (`20,000` ops) & `host_pe32test` | Shared / Host 64-bit | High | **High** (memory safety & overflow checks on `ldr.c`/`pe.c`) | **Yes (Release-critical)** | incl. in Step 4 |
| 32-bit `-m32` `host_ldrtest` & `host_ldrfuzz` (`20,000` ops) | Shared (`-m32`) | High | **High** (catches `size_t`/32-bit truncation in shared `ldr.c`) | **Yes (Retain even if i386 boot retires)** | incl. in Step 4 |
| 32-bit `-m32` `host_pe32test` (`base/ntos/mm/pe.c`) | i386 parser | High | Low (only `base/ntos/mm/pe.c`) | **Yes (Temporary i386 smoke)** | incl. in Step 4 |
| `bash tools/fetch_m16_xxd.sh` & **`bash tools/fetch_m27_utils.sh`** (SHA-256 verified pinned upstream `xxd`, `zlib v1.3.2`, `md4c v0.6.0`) | AMD64 + Host Oracle | High | Low | **Yes (Release-critical, M27 added in `v0.3.4-m27`)** | Pending M27 CI run |
| `make ARCH=amd64 RELAY=1` | AMD64 | High | High | **Yes (Release-critical)** | `12s` (Run #75 Step 5) |
| `make ARCH=amd64` (release + PE32+ DLLs + external MinGW-w64 targets incl. `EXTM23`–`EXTM27`, `XXD.EXE`, `MINIGZIP.EXE`, `MD2HTML.EXE`, `check_pe64_imports.py`) | AMD64 | High | High | **Yes (Release-critical)** | `12s` (Run #75 Step 6) |
| `make ARCH=i386` (kernel + `NATIVE.EXE` + hive + disk/TJF images) | i386 | High (on tag) | Medium (catches prototype/header drift in `39` shared C files) | **Yes (Temporary i386 smoke)** | `4s` (Run #75 Step 7) |
| `qemu-system-x86_64` boot + M1–M19 security, `XXD.EXE` oracle, `EXTM17`–`EXTM19` + `EXTM24` + `EXTM25` + `EXTM27` (`MD2HTML`/`MINIGZIP`/`XXD`) + Boot 2 persistence + `fsck.fat`/`mcopy` + `18/18` boot log self-test | AMD64 | **Critical** | **High** | **Yes (Release-critical)** | `35s` (Run #75 Step 8) |
| `qemu-system-i386` PAE+NX (`-cpu pentium3,+nx`) + `NATIVE.EXE` + `TJF`/`SE`/`COM` + `4/4` self-test | i386 | High (on tag) | Medium (verifies shared `TJF`/`SE`/FAT32 read on 32-bit) | **Yes (Temporary i386 smoke)** | `56s` (Run #75 Step 9, all 3 boots) |
| `qemu-system-i386` PAE-without-NX (`-cpu pentium3`) fallback | i386 | High (on tag) | Low (i386-only `vmm.c` branch) | **Yes (Temporary i386 smoke)** | incl. in Step 9 |
| `qemu-system-i386` no-PAE (`-cpu pentium`) clean halt + `5/5` fallback self-test | i386 | High (on tag) | Low (i386-only `boot.S` branch) | **Yes (Temporary i386 smoke)** | incl. in Step 9 |
| Milestone 20 headless QMP GUI (`EXTM20.EXE`, `6/6` PPM + `5/5` log self-test) | AMD64 | **Critical** | High | **Yes (Release-critical)** | `2s` (Run #75 Step 10) |
| Milestone 21/22 hardened integrated workflow (`EXTM21.EXE` + `XXD.EXE`, **repeated `3x` on fresh disks**, `8/8` PPM + `8/8` log self-test) | AMD64 | **Critical** | **High** | **Yes (Release-critical)** | `14s` (Run #75 Step 12) |
| Milestone 23 headless QMP multi-window GUI input & routing (`EXTM23.EXE`, `7` PPM screendumps, `8/8` PPM + `7/7` log self-test) | AMD64 | **Critical** | **High** (`ps2_input.c`, `win32k.c`, `arch64.c`, `USER32.DLL`) | **Yes (Release-critical)** | `4s` (Run #75 Step 14) |
| Milestone 24 blocking sync & console redirection verifier (`verify_qemu_log.sh --m24` + `--m24-self-test`, `8/8` mutations) | AMD64 | **Critical** | **High** (`arch64.c`, `arch64_asm.S`, `KERNEL32.DLL`, `MSVCRT.DLL`) | **Yes (Release-critical)** | `0s` (Run #75 Step 16) |
| Milestone 25 FAT32 namespace & file operations verifier (`verify_qemu_log.sh --m25` Boot 1 + Boot 2, `--m25-self-test` `10/10` mutations, host `mcopy` oracle on `XXD.HEX` & `CRT.TXT`) | AMD64 | **Critical** | **High** (`fat32.c`, `arch64.c`, `KERNEL32.DLL`, `MSVCRT.DLL`) | **Yes (Release-critical)** | `0s` (Run #75 Step 17) |
| Milestone 26 headless QMP bitmap GUI & pure Ring 3 child controls (`EXTM26.EXE`, `7` PPM screendumps, `8/8` PPM + `8/8` log self-test) | AMD64 | **Critical** | **High** (`font.c`, `win32k.c`, `ps2_input.c`, `arch64.c`, `USER32.DLL`, `GDI32.DLL`) | **Yes (Release-critical)** | `6s` (Run #79 Step 18) |
| **Milestone 27 third-party utilities & host `gcc` reference oracle verifier (`verify_qemu_log.sh --m27` Boot 1 + Boot 2, `--m27-self-test` `10/10`, `verify_m27_oracles.py --self-test` `6/6` & live `11/11` `mcopy` byte-for-byte comparison)** | AMD64 + Host Oracle | **Critical** | **High** (`msvcrt_pe64.c`, `hal64_bridge.c`, `arch64.c`, `fat32.c`, `KERNEL32.DLL`) | **Yes (Release-critical, added in `v0.3.4-m27`)** | Pending M27 CI run |
| Manual `workflow_dispatch`: `tools/verify_i386_freeze.sh i386-freeze-v0.2.38c` | Frozen i386 tag | **Authoritative tag verifier** | None (tests frozen commit `42b154e`) | **Optional (on-demand)** | ~`65s` when invoked |

## 3. Hardened Negative Self-Test Inventory (`v0.3.4-m27`)

| Suite | Command | Mutations Rejected |
| :--- | :--- | ---: |
| AMD64 boot/security log verifier | `tools/verify_qemu_log.sh --self-test` | `18/18` |
| M20 GUI log verifier | `tools/verify_qemu_log.sh --m20-self-test` | `5/5` |
| M20 QMP PPM verifier | `tools/run_m20_qmp.py --self-test` | `6/6` |
| M21/M22 integrated workflow log verifier | `tools/verify_qemu_log.sh --m21-self-test` | `8/8` |
| M21/M22 integrated QMP PPM verifier | `tools/run_m21_qmp.py --self-test` | `8/8` |
| M23 multi-window input/routing log verifier | `tools/verify_qemu_log.sh --m23-self-test` | `7/7` |
| M23 multi-window QMP PPM verifier | `tools/run_m23_qmp.py --self-test` | `8/8` |
| M24 blocking sync & redirection log verifier | `tools/verify_qemu_log.sh --m24-self-test` | `8/8` |
| M25 FAT32 namespace & CRT file ops log verifier | `tools/verify_qemu_log.sh --m25-self-test` | `10/10` |
| M26 bitmap GUI & child controls log verifier | `tools/verify_qemu_log.sh --m26-self-test` | `8/8` |
| M26 bitmap GUI & child controls QMP PPM verifier | `tools/run_m26_qmp.py --self-test` | `8/8` |
| **M27 third-party utilities log verifier** | `tools/verify_qemu_log.sh --m27-self-test` | **`10/10`** |
| **M27 host `gcc` oracle verifier** | `tools/verify_m27_oracles.py --self-test` | **`6/6`** |
| i386 PAE+NX log verifier | `tools/verify_qemu_log.sh --i386-self-test` | `4/4` |
| i386 CPU fallback log verifier | `tools/verify_qemu_log.sh --i386-fallbacks-self-test` | `5/5` |
| **Total negative mutations** | | **`119/119`** |

## 4. Reassessment & Retirement Trigger for `main` i386 Checks

Temporary i386 checks on `main` (`make ARCH=i386`, `qemu-system-i386`, and `host_pe32test`) will be formally reassessed at the **Milestone 28 (`v0.3.5`) checkpoint** (5 AMD64 milestones after M22), or earlier if an AMD64 change breaks only i386 without revealing a shared-code defect.

Possible transitions (in order of conservativeness):
1. **Trim fallback boots first:** Drop `pentium3` (PAE-no-NX) and `pentium` (no-PAE) boots from `main` while keeping `make ARCH=i386` + single `pentium3,+nx` smoke boot (retaining all 3 boots in `verify_i386_freeze.sh`).
2. **Build-only smoke:** Keep `make ARCH=i386` compile check on `main`, removing `qemu-system-i386` runtime (~`56s` saved per run).
3. **Move i386 verification entirely to the frozen tag:** Remove `make ARCH=i386` and `qemu-system-i386` from `main` CI while keeping `-m32` `host_ldrtest`/`host_ldrfuzz` if desired.

**Mandatory disclosure rule:** If i386 build or boot checks are removed from `main`, `README.md`, `docs/STATUS.md`, and this document **must** be updated in the same commit to state explicitly that current `main` is no longer verified to build or boot on i386 and that `i386-freeze-v0.2.38c` is the last verified i386 revision.
