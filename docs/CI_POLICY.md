# Paragon OS Multi-Tier CI Verification & i386 Transition Policy (`v0.5.3`)

This policy governs the GitHub Actions CI architecture for **Paragon OS** across **28 automated push/PR qualification gates** (Fast Gate `ci.yml` + dedicated milestone workflows `m45`–`m68`), **Nightly (`nightly.yml`)**, and **Release Candidate (`release-candidate.yml`)** — `30` workflow files total in `.github/workflows/`. It retains the **Option 2 i386 transition policy**, where **AMD64 (`x86_64`)** is the sole actively developed kernel target and the standalone **i386 (`x86-32`)** kernel is formally **deprecated** and preserved separately at tag `i386-freeze-v0.2.38c` (`42b154e`).

- **Current Published Release (`v0.5.3`, `2026-12-24`):** [Release `v0.5.3`](https://github.com/SEASONINREVERSES/paragon-os/releases/tag/v0.5.3) (`832d217`, [PR #33](https://github.com/SEASONINREVERSES/paragon-os/pull/33), `28/28` CI gates green).
- **Important distinction on ABI enforcement:** Printed export counts are informational only. Live append-only ABI contract enforcement across all **11 PE64 DLLs (`782` locked exports, `0` retired ordinals)** and `IMAGE_FILE_RELOCS_STRIPPED` fixed-base refusal are enforced by **WO 5** (`m45-chunk2.yml` + `m60-5-unified-bundle.yml`).
- **Important distinction on Fast Gate vs. RC Qualification:** A green Fast Gate (`ci.yml`) run is never a substitute for a passing `release-candidate.yml` WO 7 offline double-build + exact-media qualification run.

## 1. Workflow Architecture (`30` Workflows in `.github/workflows/`)

> **Binding Rule:** **All milestones run the Fast Gate (`ci.yml`).** Milestone, Nightly, and Release Candidate workflows provide additional coverage, **not** exemptions. Zero `continue-on-error` is permitted on any required gate. A skipped, blocked, or unverified mandatory check does **not** count as passed.

| Tier / Group | Workflow File(s) | Triggers | Scope & Verification |
| :--- | :--- | :--- | :--- |
| **Tier 1 — Fast Gate** | `ci.yml` | Every `push`/`pull_request` (`main`) & `workflow_dispatch` | Host tests (`make host-check`), 64-bit ASan+UBSan & `-m32` loader/PE32 fuzzers, M31 reuse/license/sentinel gate, parameterized `verify_m43_release_audit.py`, AMD64 `RELEASE` + `RELAY=1` builds, deprecated `ARCH=i386` build-only smoke, M1–M29 QEMU/QMP/oracle suites, M30 bundle + 4-boot check, M44 GRUB `2.14` / QMP installer / 3-VM ISO-detached boot / RTL8139 + AC'97 qual. |
| **Tier 2 — Nightly** | `nightly.yml` | Daily (`0 7 * * *` UTC) & `workflow_dispatch` | Toolchain recording, M31 reuse check, host + ASan+UBSan + `-m32` suites, `M31-T04` clean double-build check on `apex_krnl64.elf`, clean AMD64 + i386 builds, and 4-boot M30 check. |
| **Tier 3 — Release Candidate** | `release-candidate.yml` | Manual `workflow_dispatch` (`expected_version`) | **Digest-pinned offline container (`--network=none`) WO 7 double-build** proving byte-identical `apex_krnl64.elf`, ISO, disk template, `.tar.gz`, and `.zip`; immutable RC bundle upload; dependent Job 2 verifying pre/post SHA-256, M30 4-boot, and mandatory WO 6 lifecycle / `#PF` containment / same-boot desktop gate. **Never auto-tags.** |
| **M45–M49 Foundation & Runtime Gates** | `m45-chunk2.yml`, `m45-chunk3-container.yml`, `m45-wo8-qt-qual.yml`, `m46-virtio-gpu.yml`, `m47-pe64-loader-qual.yml`, `m48-wine-pe64-qual.yml`, `m49-pe-qt-qual.yml` | Push/PR / path-scoped / manual | WO 3–WO 5 ABI & Windows parity, WO 7 build container, `virtio-gpu` 2D + BGA fallback, streaming PE64 loader, upstream Wine `10.0` (`SHLWAPI`/`VERSION`), upstream ICU-free Qt `5.15.2` (`WO8QT.EXE`) + `15` MIT Tier 2 DLLs. |
| **M51–M59 Integrated OS Gates** | `m51-integrated-runtime.yml`, `m52-debug-lfn.yml`, `m53-live-internet.yml`, `m54-usb-display-clipboard.yml`, `m55-explorer-taskmgr.yml`, `m56-winnt-compat.yml`, `m57-browser-bringup.yml`, `m58-cmd-dos-shell.yml`, `m59-atapi-cdrom-iso9660.yml` | Push/PR (`main`) & `workflow_dispatch` | `512 MiB` integrated Qt+Wine runtime, Win NT PE64 debug suite + writable VFAT LFN, live SLIRP RTL8139 networking, USB xHCI HID/MSC + high-res modes + Clipboard, `APEXEXP`/`APEXTMGR`/`SHELL32`, ChaCha20 CSPRNG + crypto DLLs, `APEXWEB` + UXP staging, Ring 3 `CMD.EXE`, and ATAPI ISO9660 (`D:\`). |
| **M60–M64 UEFI & Storage Gates** | `m60-uefi-ovmf-boot.yml`, `m60-5-unified-bundle.yml`, `m61-storage-partmgr.yml`, `m62-sata-ahci.yml`, `m63-nvme-pcie-ecam.yml`, `m64-virtio-scsi.yml`, `m64-uefi-gpt-install.yml` | Push/PR (`main`) & `workflow_dispatch` | Dual Legacy BIOS + 64-bit UEFI OVMF boot, unified staging manifest & 11-DLL WO 5 ABI, `apex_blk`/`apex_vol` + `DISKPART.EXE`, SATA/AHCI (`q35`), NVMe + `MCFG`/ECAM/MSI-X (`q35`), `scsi_core` + VirtIO-SCSI, and ISO-detached UEFI OVMF GPT/ESP cold boot on AHCI & NVMe. |
| **M65–M68 NT Fundamentals Gates** | `m65-mm-vad-heap-sections.yml`, `m66-exec-sync-hygiene.yml`, `m67-win32k-shell-contracts.yml`, `m68-shell-decouple-rc.yml` | Push/PR (`main`) & `workflow_dispatch` | M65 VAD/4-state PFN/Slab Heap/Sections/Pool Tags, M66 IOCP/`ERESOURCE`/WDM/Verifier/Export Hints, M67 1,024-slot Shadow GDI/DIBs/ARGB/input queues/shell contracts, and M68 `WINLOGON.EXE` + `PRGNDESK.EXE` + 500-cycle WinSE soak + Lucovsky SEH + OOP `'MDMP'` crash capture. |

## 2. Active i386 Transition Policy (Option 2) — Default Checks vs. Manual Opt-Ins

| Area | Active Policy | Trigger / Enforcement |
| :--- | :--- | :--- |
| AMD64 builds and release-critical tests | **Required** (zero `continue-on-error`) | Every push/PR (`ci.yml` + `m45`–`m68`), `nightly.yml`, `release-candidate.yml` |
| **Default checkout i386 build smoke (`make ARCH=i386`)** | **Active on workflow checkout** (Option 2) | Every push/PR (`ci.yml`), `nightly.yml`, `release-candidate.yml` |
| **Default `-m32` host & PE32 tests (`host_pe32test`, `host_ldrtest`, `host_ldrfuzz`)** | **Required independently of the i386 kernel** | Every push/PR (`ci.yml`), `nightly.yml`, `release-candidate.yml` |
| **Manual opt-in #1 — Checkout `qemu-system-i386` 3-boot verification** | Runs `qemu-system-i386` (`pentium3,+nx`, fallback, `pentium` halt) against the current checkout | Manual `workflow_dispatch` in `ci.yml` with `verify_i386_freeze_tag: true` only |
| **Manual opt-in #2 — Separate frozen-ref verifier (`tools/verify_i386_freeze.sh`)** | Clean-checkout reproduction of `i386-freeze-v0.2.38c` (`42b154e`) | Manual `workflow_dispatch` in `ci.yml` with `verify_i386_freeze_tag: true` (or local Ubuntu `x86_64` run) |

> **Mandatory Disclosure (Option 2 — Build-Only i386 Smoke):**
> Current branches are compile-checked (`make ARCH=i386`) and `-m32` host-tested (`host_ldrtest`/`host_ldrfuzz` `20,000` ops + `host_pe32test`) on every push and PR, **but are not automatically booted on `qemu-system-i386`**. Both `qemu-system-i386` checkout booting and separate frozen-ref reproduction require manual `workflow_dispatch` (`verify_i386_freeze_tag: true`). The standalone i386 kernel is officially **deprecated**; **`i386-freeze-v0.2.38c` (`42b154e`) is the last verified boot baseline for i386.** Zero i386 source files have been deleted.

## 3. Historical M44 (`v0.4.5`) Negative Self-Test Ledger (`295/295`)

*Historical ledger preserved from the published `v0.4.5` (`3f562b1` / CI Run #142) M44 closeout (`286/286` automatic on push/PR + `9/9` manual i386 dispatch = `295/295`). Subsequent milestone self-tests (`M45`–`M68`) run in their respective dedicated workflows listed in §1.*

| Suite | Command | Automatic on push/PR? | Mutations Rejected |
| :--- | :--- | :--- | ---: |
| AMD64 boot/security log verifier | `tools/verify_qemu_log.sh --self-test <log>` | Yes | `18/18` |
| M20–M30.1 log, QMP PPM, oracle, hardening & bundle verifiers | `verify_qemu_log.sh` + `run_m20..m30` + `build_release_bundle.py` | Yes | `155/155` |
| M31 reuse controls, license & sentinel verifier | `tools/verify_m31_reuse_controls.py --self-test` | Yes | `8/8` |
| M32–M39 & M41–M42 subsystem log verifiers (`10 × 6`; M40 exFAT removed) | `tools/verify_qemu_log.sh --m32..m42-self-test` | Yes | `60/60` |
| M43 / M44-11 parameterized release audit verifier | `tools/verify_m43_release_audit.py --self-test` | Yes (Fast Gate + RC) | `10/10` |
| M44 GRUB `2.14` GPG (`9/9`), transplant (`6/6`), QMP (`6/6`), Boot E2E (`4/4`), Net/Audio (`10/10`) | `tools/{verify_m44_*,run_m44_*} --self-test` | Yes | `35/35` |
| **Historical M44 subtotal automatic on push/PR** | | | **`286/286`** |
| i386 PAE+NX (`4/4`) & CPU fallback (`5/5`) log verifiers | `tools/verify_qemu_log.sh --i386*-self-test <log>` | Manual `workflow_dispatch` | `9/9` |
| **Historical M44 total negative self-tests** | | | **`295/295`** |

## 4. Criteria for Dropping Mainline `make ARCH=i386` (Option 3)

**Option 2 remains active with zero i386 source deletions.** Dropping the `make ARCH=i386` build-only requirement (**Option 3**) requires **all five** criteria below:

1. **Tag & preservation verified:** `SEASONINREVERSES/paragon-os-i386` (rooted at `i386-freeze-v0.2.38c` / `42b154e`) remains publicly accessible and verified.
2. **Concrete trigger on `main`:** Either an AMD64 architectural change requires non-trivial throwaway i386 kernel shims, **or** maintainers open a dedicated cleanup PR executing Bucket **B1** removal (`docs/I386_SHARED_CODE_AUDIT.md` §8).
3. **PE32 & `-m32` host validation MUST remain active (non-negotiable):** Removing `make ARCH=i386` must never disable `host_pe32test` (64-bit ASan+UBSan and `-m32`), `host_ldrtest`, or `host_ldrfuzz` (`20,000` ops each).
4. **Separate reviewable PR:** Dropping `make ARCH=i386` lands in its own dedicated PR keeping `base/ntos/mm/pe.c`, `public/include/apex_pe.h`, `tools/host_pe32test.c`, `tools/mkpe32.py`, and `tools/verify_i386_freeze.sh` intact.
5. **Same-commit documentation update:** `README.md`, `docs/STATUS.md`, `docs/CI_POLICY.md`, and `docs/I386_SHARED_CODE_AUDIT.md` are updated in the same commit.
