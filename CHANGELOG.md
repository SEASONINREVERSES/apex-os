# Changelog

## [0.5.3] - 2026-12-24 (AMD64 — NT Fundamentals Overhaul, M65–M68)
### Added
- **M65 — Memory Manager Overhaul:** Per-process VAD tree (`mm_vad64.c`), 4-state PFN lifecycle, slab-backed Process Heap, shared Section Objects with COW & demand-zero guard-stack growth, mandatory 4-byte pool tags, `mm-stats`, and `pool-tags`.
- **M66 — Executive Concurrency, Driver Primitives & Kernel Modularization:** `ERESOURCE` reader/writer locks with lock-hierarchy diagnostics (`locks`), `KeSynchronizeExecution`, RDTSC cycle accounting, priority boost/decay, IOCP, `CancelSynchronousIo`, WDM PDO→FDO lifecycle, 1s I/O timers, Kernel Verifier, modular `sys_net.c`/`sys_sysmon.c`/`sys_m66.c`, `exec-stats`, and `m66-selftest`.
- **M67 — `win32k.sys` Scaling, Input Queues & Shell Contracts:** 1,024-slot Shadow GDI table (`m67_win32k.c`, `sys_m67.c`), cross-process handle isolation, zero-copy DIBs, GDI batching, GIQ integer rasterizers & fixed-point ARGB compositing, per-thread input queues with 16-slot key-up headroom, hung-window frosting + `SendMessageTimeout`, `AttachThreadInput`, `SPI_SETWORKAREA`, 3-tier Z-order bands, `RegisterShellHookWindow`, `RegNotifyChangeKeyValue` + `LastKnownGood` rollback, `tools/gen_mingw_def.py`, `win32k-stats`, and `m67-selftest`.
- **M68 — Ring 3 Shell Decoupling, Lucovsky SEH & Out-of-Process Crash Capture:** Ring 3 `WINLOGON.EXE` crash-only session supervisor + `PRGNDESK.EXE` decoupled desktop shell, Lucovsky 1st/2nd-chance SEH dispatcher (`m68_seh_winlogon.c`, `sys_m68.c`), Ring 0 out-of-process crash capture resilient to trashed user `RSP` with 128 KiB `'MDMP'` headers & NMI dump telemetry, WinSE 500-cycle soak gate, `winlogon-stats`, and `m68-selftest`.

## [0.5.2] - 2026-12-23 (AMD64 — Storage, Volume Management & UEFI GPT Overhaul, M61–M64)
### Added
- **M61 — Unified Block/Volume Layer & `DISKPART.EXE`:** Added `apex_blk`/`apex_vol` (`blk_core.c`, `part_mgr.c`), MBR & CRC32-verified UEFI GPT partitioning, FAT32 and multi-group `ext2` formatting, SSDT Table 2 storage syscalls (`0x2030`–`0x2039`), Ring 3 `DISKPART.EXE`, and host `sgdisk`/`fsck.fat`/`e2fsck` QEMU qualification.
- **M62 — SATA / AHCI 1.3.1 Driver:** Added `drivers/storage/ahci.c` (`ahci0..N`, `ahci-info`) qualified on QEMU `-machine q35` (`ich9-ahci`).
- **M63 — NVMe 1.4 + ACPI `MCFG` / PCIe ECAM & MSI-X Core Affinity:** Added `drivers/bus/pcie_ecam.c` (`mcfg-info`, `PcieConfigureMsixAffinity()`) and `drivers/storage/nvme.c` (`nvme0..N`, `nvme-info`) qualified on QEMU `-machine q35 -device nvme`.
- **M64 — Unified SCSI Core, VirtIO-SCSI PCI & ISO-Detached UEFI OVMF GPT/ESP Boot:** Added `drivers/storage/scsi_core.c` (refactored `atapi.c` and USB MSC in `xhci.c`), `drivers/storage/virtio_scsi.c` (`vscsi0..N`, `vscsi-info`), UEFI Multiboot2 ACPI `MCFG` handoff (`PcieEcamSetAcpiRoot()`), `Hal64InitPicAndPit()` `cli` guard, ISO-detached 64-bit UEFI OVMF GPT/ESP cold-boot CI gate on both AHCI and NVMe (`m64-uefi-gpt-install`), and refreshed `docs/PARAGON_OS_MANUAL.md`.

## [0.5.1.1] - 2026-12-22
### Added
- **M60 — Dual Legacy BIOS + 64-bit UEFI Boot:** Multiboot2 (`0xE85250D6`) header + `4 GiB` early direct physical map (`boot64.S`), host-tested Multiboot2 tag parser (`base/boot/multiboot2.c`), UEFI GOP linear framebuffer backend (`drivers/video/gop_fb.c`), ACPI RSDP handoff (`drivers/acpi/acpi_pm.c`), `boot-info` diag command, and live Dual BIOS + OVMF UEFI CI gate.
- **M60.5 — Unified Release Bundle, 11-DLL WO 5 ABI & SPDX Licenses:** Declarative `Makefile` / `tools/release_payload_manifest.json` / `tools/build_release_bundle.py` staging of all 11 PE64 DLLs and Ring 3 apps (`CMD.EXE`, `APEXEXP.EXE`, `APEXTMGR.EXE`, `APEXWEB.EXE`), 7 new `base/subsys/contracts/*.exports.json` contracts, verbatim SPDX `COPYING.MPL-2.0` + `COPYING.GPL-2.0`, and single-session M52–M60 live QEMU smoke gate.

## [0.5.1] - 2026-12-21 (AMD64 — M51–M59 Complete)

- **Operating & Developer Manual (`docs/PARAGON_OS_MANUAL.md`):** Added comprehensive manual with projected bare-metal & QEMU VM minimum/recommended system requirements, File Manager, Task Manager, `CMD.EXE` & kernel shell reference, networking, native Windows NT PE64 binary debugging workflow, and QEMU troubleshooting.
- **M59 (`b59a2eb`, [PR #17](https://github.com/SEASONINREVERSES/paragon-os/pull/17)):** ATAPI CD-ROM PIO driver (`0x170`/`0x1F0`, SCSI `READ(12)`) + read-only ISO9660 filesystem auto-mounted as `D:\` for kernel (`cd-info`, `cd-ls`, `cd-cat`) and Ring 3 Win32 user space.
- **M58 (`e70e759`, [PR #16](https://github.com/SEASONINREVERSES/paragon-os/pull/16)):** Full Ring 3 `CMD.EXE` (CP/M–DOS syntax, `.bat`/`.cmd` scripting, `>`/`>>` redirection, `%VAR%` expansion, `TASKLIST`, `TASKKILL`, `IPCONFIG`, `APEXCTL`).
- **M57 (`317df81`, [PR #15](https://github.com/SEASONINREVERSES/paragon-os/pull/15)):** Stepping-stone HTTP/1.1 + HTML/DOM browser (`APEXWEB.EXE`), `COPYING.MPL-2.0`, and Firefox/UXP staging & import audit tooling.
- **M56 (`0909ef8`, [PR #14](https://github.com/SEASONINREVERSES/paragon-os/pull/14)):** Kernel ChaCha20 CSPRNG (`0x2024..0x2025`), `BCRYPT.DLL` (CSPRNG + FIPS 180-4 SHA-256), `CRYPT32.DLL`, `NTDLL.DLL`, and `ADVAPI32.DLL`.
- **M55 (`be433df`, [PR #13](https://github.com/SEASONINREVERSES/paragon-os/pull/13)):** Source-informed File Explorer (`APEXEXP.EXE`), Task Manager (`APEXTMGR.EXE`), `SHELL32.DLL`, and kernel sysmon syscalls (`0x2020..0x2023`).
- **M54 (`2cd7457`, [PR #12](https://github.com/SEASONINREVERSES/paragon-os/pull/12)):** PCI USB `xHCI` 1.1, HID keyboard/mouse, USB Mass Storage (FAT32 LFN & `ext2`), `1024x768`/`1280x720` display modes, and kernel-backed Win32 Clipboard.
- **M53 (`2ed86c4`, [PR #11](https://github.com/SEASONINREVERSES/paragon-os/pull/11)):** Live SLIRP Internet connectivity over RTL8139 (DHCPv4, ARP, RFC 1035 DNS, TCP/UDP) + Ring 3 `WS2_32.DLL` and `IPHLPAPI.DLL`.
- **M52 (`5f15289`, [PR #10](https://github.com/SEASONINREVERSES/paragon-os/pull/10)):** Win NT PE64 Debugging Suite (`tools/apex_deps.py`, `[DBG_LOAD]`, `[ODS]`, `[STUB_HIT]`, `.pdata` crash stack-trace dumper) + full read/write VFAT LFN (`fsck.fat -n` verified).
- **M51 (`b607792`, [PR #9](https://github.com/SEASONINREVERSES/paragon-os/pull/9)):** `512 MiB` out-of-the-box integrated runtime (ICU-free Qt `5.15.2`, Wine `10.0` PE64 DLLs, `15` MIT Tier 2 DLLs, `COPYING.LGPL-3.0`) qualified on BGA + `virtio-gpu` 2D.

## [0.5.0] - 2026-12-19 (Release Candidate — M45–M50)

### M50 — `v0.5.0` Release Preparation & Documentation Overhaul ([PR #7](https://github.com/SEASONINREVERSES/paragon-os/pull/7) merged at `fcd84b4` + Phase 3 RC)
- Fixed `.github/workflows/nightly.yml` (`M31-T04`) missing `mkdir -p build/nightly` after `make ARCH=amd64 clean`.
- Wired M46 (`virtio-gpu` 2D + BGA fallback), M47 (PE64 loader/VMM/LFN + 671 core DLL ABI contracts), M48 (offline Wine `10.0` PE64 DLLs + `LGPL-2.1` corresponding-source bundle), and M49 (dual-backend BGA + `virtio-gpu` 2D ICU-free Qt `5.15.2` + same-boot `gui-release` recovery) into `.github/workflows/release-candidate.yml` consuming the exact immutable WO 7 RC bundle with pre/post SHA-256 verification (while keeping all standalone companion workflows intact).
- Refreshed `README.md`, `docs/ROADMAP.md`, `docs/STATUS.md`, `docs/DOCS_INDEX.md`, `THIRD_PARTY_LICENSES.md`, and added `docs/M50_PROMOTION_CHECKLIST.md` and pre-promotion draft `docs/RELEASE_NOTES_v0.5.0.md` (`VERSION` remains `0.4.5` pending owner promotion approval).

### M49 — Upstream PE64 Qt 5.15.2 Closure (Merged to `main` at `eef1ce4`, [PR #6](https://github.com/SEASONINREVERSES/paragon-os/pull/6), `2026-12-19`)
- Closed 100% of static PE32+ OS imports (`8` PEs, `21` OS DLLs, `1,129` OS import refs, `0` missing) for pinned official ICU-free Qt `5.15.2` (`win64_mingw81`, `WO8QT.EXE` + `platforms/qwindows.dll`) via append-only core DLL contracts (`671` total exports: `KERNEL32=224`, `MSVCRT=238`, `USER32=156`, `GDI32=53`; all `331` locked `v0.4.5` ordinals intact; `GDI32.DLL` strictly 2 sections; `USER32.DLL` free of `GDI32.DLL` imports) plus `15` reproducible MIT Tier 2 DLLs (`102` exports, `Build 1 == Build 2`).
- Raised `APEX_LDR_MAX_MODULES` (`32` → `64`), Ring 3 stacks (`16 KiB` → `256 KiB`), added Ring 3 `LdrInitializeThunk` static-DLL `DllMain` trampoline, `O(1)`-pool read-only file streaming + VFAT LFN path resolution in `arch64.c`, TEB-backed `TlsAlloc`/`TlsSetValue`, W^X-safe `.rdata` pseudo-reloc `VirtualProtect`, Win32 `WM_*` / `SetTimer` / `MsgWaitForMultipleObjectsEx` / paired `WM_KEYUP` input handling.
- Qualified live on **both** BGA `800x600x32` and pure `virtio-gpu` 2D ([M49 Run `50406407864`](https://github.com/SEASONINREVERSES/paragon-os/actions/runs/50406407864)): `63,456` `#1E50A0` → `#1E963C` pixel transition on real QMP `Space`, clean `Escape` close (`rc=0`), `0 B` pool / `0` PFN / `0` handle leaks, same-boot `gui-release` desktop recovery (`rebooted=false`, `DESKTOP_SESSION_DONE clean=1`), clean `fsck.fat`, and `\APEX\` untouched.

### M48 — Upstream Wine 10.0 PE64 DLL Integration (Merged to `main` at `988c4b9`, [PR #5](https://github.com/SEASONINREVERSES/paragon-os/pull/5), `2026-12-18`)
- Pinned upstream `wine-10.0` (`2e9cb99369e5ead9d7fe9836dcd43c05e42890bc`, `LGPL-2.1-or-later`), vendored unmodified upstream sources under `third_party/imported/wine-10.0/` with hash verifier (`tools/m48_wine/verify_wine_pin.py`), and froze `docs/M48_NAMESPACE_BOUNDARY.md`.
- Built reproducible offline `SHLWAPI.DLL` and `VERSION.DLL` (`Build 1 == Build 2`, `.reloc` + `.pdata`, `LGPL-2.1` corresponding-source tarball) and qualified live QEMU `M48-T01`–`T06` + WO 6 `0` leaks + native `windows-latest` parity ([M48 Run `50250686086`](https://github.com/SEASONINREVERSES/paragon-os/actions/runs/50250686086)).

### M47 — PE64 Loader, VMM & Storage Prerequisites (Merged to `main` at `1ac2157`, [PR #4](https://github.com/SEASONINREVERSES/paragon-os/pull/4), `2026-12-17`)
- Added read-only VFAT LFN resolution & streaming range reader (`drivers/fs/fat32.c`), `O(1)`-pool page-backed streaming PE64 image loader (`>= 34 MiB`) + `2.5 GiB` rebase VA arena + fixture-scoped DLL lookup with `\APEX\` anti-shadowing (`vmm64.c`), topological `DllMain` attach/reverse detach + PE32+ static TLS dir 9 + `.pdata` dir 3 (`ldr.c`), and guest-usable x64 `UNWIND_INFO` virtual unwinding (`kernel32_pe64.c`).
- Qualified live QEMU `M47-T01`–`T06` on a disposable 128 MiB FAT32 volume (`34 MiB` DLL streamed at `~286 KiB` peak pool, `0` leaks) + native `windows-latest` parity ([M47 Run `50134979797`](https://github.com/SEASONINREVERSES/paragon-os/actions/runs/50134979797)).

### M46 — PCI `virtio-gpu` 2D & BGA Fallback (Merged to `main` at `b7cbc9b`, [PR #2](https://github.com/SEASONINREVERSES/paragon-os/pull/2), `2026-12-17`)
- Implemented PCI `virtio-gpu-pci` 2D (`800x600x32`, `B8G8R8X8_UNORM`, 2D-only) display scanout (`drivers/video/virtio_gpu.c`) with automatic BGA fallback (`no_device` & `apex_virtio_gpu=fail`), deterministic offline `APEX_BUILD_ID`, and Ring 3 `SYSCALL64_USER_END_PAINT` dirty-rect scanout flushing.
- Qualified `M46-T01`–`T07` including same-boot post-fault `EXTM28.EXE` launch, pixel swatch check, clean exit, and desktop restoration on pure `virtio-gpu-pci` ([M46 Run `50007626260`](https://github.com/SEASONINREVERSES/paragon-os/actions/runs/50007626260)).

### M45 — Third-Party Audit Remediation (Merged to `main` at `104667f`, [PR #1](https://github.com/SEASONINREVERSES/paragon-os/pull/1), `2026-12-15`)
- Migrated `Makefile` multi-output rules to GNU Make `4.3+` grouped targets (`&:`) with depfile tracking (WO 3), added Windows/Apex PE64 parity & guest SHA-256 provenance (WO 4), locked `331` core DLL ABI contracts & fixed-base refusal (WO 5), mandatory WO 6 zero-leak lifecycle & post-fault BGA desktop gate, WO 7 digest-pinned offline double-build media reproducibility, and scoped WO 8 PE Qt gap audit.

## [0.4.5] - 2026-12-14 (Published GitHub Latest Pre-Release)

- **Published GitHub Release:** [Release `v0.4.5`](https://github.com/SEASONINREVERSES/paragon-os/releases/tag/v0.4.5) published `2026-12-14T08:21:33Z` (annotated tag `02783a7` → commit `60093b9`; 13 assets incl. GPL corresponding source; shipped binaries built from designated commit `3f562b1` / [RC Run #5 `49166917593`](https://github.com/SEASONINREVERSES/paragon-os/actions/runs/49166917593)). Published `v0.4.5` evidence establishes kernel ELF repeatability, not byte-identical published media (full media double-build repeatability was added subsequently in post-release M45 WO 7).
- *Historical pre-publication M44 Phase A/B/D entry preserved verbatim below.*

## [Unreleased] - M44 Release Readiness (`v0.4.5` Finalized — Unpublished on `m44-release-readiness`, 2026-12-14 UTC)

### Summary
- Retargeted Milestone 44 (`m44-release-readiness`) to **`v0.4.5`** (AMD64 Developer Preview); **`v0.5.0` is deferred** until genuine upstream Qt (`libqapex` QPA plugin) and genuine upstream Wine / Win32 NT PE64 compatibility layers are operational. **Phase A (`VERSION=0.4.1`)** passed [CI Run #140](https://github.com/SEASONINREVERSES/paragon-os/actions/runs/49162031099) at `6b8a45c` and passed Phase A verification (`2026-12-13`). **Phase B (`VERSION=0.4.5`)** passed [RC Run #5](https://github.com/SEASONINREVERSES/paragon-os/actions/runs/49166917593) (`20/0/0` API) and [CI Run #142](https://github.com/SEASONINREVERSES/paragon-os/actions/runs/49166920501) (`53/2/0` API) at designated artifact-producing commit **`3f562b184a11a08fe08ff64e948ea20438e1b1ef`** and passed Phase B readiness review (`2026-12-13`) with disposition **`GO WITH OWNER-APPROVED LIMITATIONS`**. **Phase D (`2026-12-14` UTC, owner-approved)** finalizes the 9 active markdown docs via a doc-only commit verified by normal `ci.yml` (no RC rebuild), retaining `3f562b1` / RC Run #5. **`v0.4.5` remains `[Unreleased]` (not merged, tagged, or published; Phase E held separately).**
- **Commits 1–1c (`c699440`, [CI Run #121](https://github.com/SEASONINREVERSES/paragon-os/actions/runs/48916094841), `44/2/0`):** M44-03/05 release-readiness stabilization (`elf_phys_end=0x007311E4`).
- **Commits 2–2c (`572d9e0`, [CI Run #124](https://github.com/SEASONINREVERSES/paragon-os/actions/runs/48932607741), `46/2/0`):** M44-06 interactive GUI installer QMP harness (`tools/run_m44_qmp.py`, `6/6` self-test, 5 scenarios, 16 PNGs).
- **Task D Checkpoint 1 (`6285ccd`, [CI Run #130](https://github.com/SEASONINREVERSES/paragon-os/actions/runs/49045576810), `50/2/0`):** Unmodified upstream GNU GRUB `2.14` (`GPL-3.0-or-later`) fetch, SHA-256 + OpenPGP primary-key signature verification (`tools/verify_m44_gpg.py`, `9/9` self-test), `i386-pc` stage extraction (`tools/build_m44_grub_stages.sh`), and decoy-halt transplant check (`tools/verify_m44_grub_transplant.py`, `6/6` self-test).
- **Commit 3 (`b24e5ec`, [CI Run #134](https://github.com/SEASONINREVERSES/paragon-os/actions/runs/49052112228), `52/2/0` API):** M44-04 independent 3-VM cold-boot ISO-detached FAT32/ext2 install & boot E2E (`tools/run_m44_boot_e2e.py`, `4/4` self-test, 5 PNGs, 5/5 M28 SHA-256 parity, `fsck.fat=0`, `e2fsck=0`).
- **exFAT Removal (`d17fef7`, [CI Run #135](https://github.com/SEASONINREVERSES/paragon-os/actions/runs/49054998074), `51/2/0` API):** Shelved and removed M40 exFAT indefinitely (`exfat=SHELVED_REMOVED`) in favor of future `ext3` (detailed below).
- **Commit 4 (`8a54932`, [CI Run #138](https://github.com/SEASONINREVERSES/paragon-os/actions/runs/49116186875), `53/2/0` API):** M44-08 isolated-peer QEMU RTL8139 (`0x10EC:0x8139`) network qualification and M44-09 playback-only QEMU Intel ICH AC'97 (`0x8086:0x2415`) audio WAV/DFT + combined-mute qualification (`tools/run_m44_net_audio_qual.py`, `elf_phys_end=0x0067A204`, `15` PE32+ images / `649` imports resolved cleanly).
- **Phase D (`2026-12-14` UTC, doc-only finalization — owner-approved):** Finalized `docs/RELEASE_NOTES_v0.4.5.md`, `docs/M44_RELEASE_CLOSEOUT_REPORT.md` (marked `FINALIZED — UNPUBLISHED`), `docs/M44_CAPABILITY_MATRIX.md`, `README.md`, `CHANGELOG.md`, `docs/STATUS.md`, `docs/ROADMAP.md`, `docs/CI_POLICY.md`, and `docs/DOCS_INDEX.md` with verbatim `3f562b1` RC Run #5 & CI Run #142 evidence, strict kernel-only (not ISO) reproducibility wording, full GPL corresponding-source pre-publication plan (GRUB `2.14` `GPL-3.0-or-later` and ReactOS `null.c` `GPL-2.0-or-later`, flagging absence of root `COPYING.GPL-2.0`), and Phase E pre-publication checklist. Zero code, workflow, script, or bundled-input edits; verified by normal `ci.yml` only (retaining `3f562b1` / RC Run #5).
- **Phase B (`a43c44f` → `3f562b1`, `VERSION=0.4.5`, `2026-12-13` UTC — COMPLETE & ACCEPTED):** Commit 6 (`a43c44f`) bumped `VERSION` and `public/include/apex_types.h` to `0.4.5`; parameterized `tools/build_release_bundle.py` (adding ReactOS `null.c` to `NOTICES.txt` and §24.8 wording), `tools/run_m30_qualification.py`, `tools/verify_qemu_log.sh`, `tools/run_m44_boot_e2e.py`, and `.github/workflows/ci.yml` to read `VERSION`; set `release-candidate.yml` default to `0.4.5` and wired cached, OpenPGP-verified GNU GRUB `2.14` into `release-candidate.yml` ([CI Run #141](https://github.com/SEASONINREVERSES/paragon-os/actions/runs/49163966229) PASS `53/2/0`; failed predecessor [RC Run #4](https://github.com/SEASONINREVERSES/paragon-os/actions/runs/49163969297) `13/6/1` step 12: `make clean` deleted `build/rc/` metadata). Commit 6b (`3f562b1`, `.github/workflows/release-candidate.yml` `+6 / -1`) preserved `build/rc/` across `make clean`, passing **[RC Run #5](https://github.com/SEASONINREVERSES/paragon-os/actions/runs/49166917593) (`20/0/0` API)** and **[CI Run #142](https://github.com/SEASONINREVERSES/paragon-os/actions/runs/49166920501) (`53/2/0` API)** with 4-way byte-identical kernel ELF `68a62d4912c02fd4c3491bfe6067d87237988e3b8a403ec20a0237ea1e659d20`. Passed Phase B readiness review (`2026-12-13`, `GO WITH OWNER-APPROVED LIMITATIONS`).
- **Commit 5 → 5b (`0f4ca07` failed predecessor [CI Run #139](https://github.com/SEASONINREVERSES/paragon-os/actions/runs/49119449204) `48/6/1` on `ASSET_VER_RE` → `6b8a45c` [CI Run #140](https://github.com/SEASONINREVERSES/paragon-os/actions/runs/49162031099) PASS `53/2/0` API, `elf_phys_end=0x0067B204`, `c_scanned=85`, Phase A closeout at `VERSION=0.4.1`):**
  - **Fixed (`net/ndis/ndis.c`):** Changed RTL8139 `RCR` from `0x0000008FU` (`WRAP=1`) to `0x0000000FU` (`WRAP=0`) so hardware wraps incoming DMA frames strictly inside the 8,192-byte receive ring matching `NdisPollReceiveFrame()`, and widened header-offset and ring-advance arithmetic to explicit `uint32_t` modulo `RTL_RX_RING_SIZE` (`8192U`).
  - **Added (`net/tcpip/m44_net_qual.c`, `tools/run_m44_net_audio_qual.py`):** Ordinary-valid-frame RTL8139 receive-ring boundary-crossing regression (`18 × 500 B` UDP `40047 -> 10.0.2.2:9045`, `M44W` → `M44R` XOR `0x3C`), asserting `rcr=0x0000000F`, `18/18` byte-exact replies, exact modulo-8192 `CAPR+16`/`CBR` advancement, `wraps >= 1`, `post_wrap_ok >= 1`, and exact stack/wire/endpoint packet parity (`10/10` negative self-tests).
  - **Added (M44-07 / M44-10 / M44-14):** `docs/M44_CAPABILITY_MATRIX.md`, `docs/CREDITS.md` (with deferred Qt/KDE acknowledgment), Phase A drafts `docs/RELEASE_NOTES_v0.4.5.md` and `docs/M44_RELEASE_CLOSEOUT_REPORT.md`; prepended italic archive blockquote banners to `docs/M38_*` and `docs/M39_*` (bodies preserved verbatim) clarifying `wine_dll_m38.c` and frozen `qt_widgets_m39.c` are internal Paragon-native C11 prototypes with upstream Wine/Qt deferred to `v0.5.0`.
  - **Changed (M44-11):** Parameterized `tools/verify_m43_release_audit.py` with mandatory `--expected-version`, `public/include/apex_types.h` version-macro matching, `--require-elf` (hard failure instead of `SKIP_NO_ELF`), and optional `--release-notes` and `--checksums` verification (`10/10` negative self-tests); wired both `.github/workflows/ci.yml` and `.github/workflows/release-candidate.yml` (pre- and post-bundle).
  - **Changed (M44-12 / M44-13 / M44-14):** Reconciled `third_party/UPSTREAM_MANIFEST.json`, `THIRD_PARTY_LICENSES.md`, `docs/UPSTREAM_INVENTORY.md`, `README.md`, `docs/STATUS.md`, `docs/ROADMAP.md`, `docs/CI_POLICY.md` (`286/286` automatic / `295/295` total negative self-tests), and `docs/DOCS_INDEX.md` (removed source-informed clean-room wording, fixed GRUB script filenames, corrected published `v0.4.0`/`v0.4.1` GitHub pre-release status); refreshed `Publish coverage summary` in `.github/workflows/ci.yml`.

<!-- Note: The historical v0.2.35 and v0.2.34 sections immediately below precede older [Unreleased] entries in repository history and are preserved verbatim. -->

## v0.2.35 — Milestone 18: Writable FAT32 Application Files
- Implemented bounded `\APEX\<8.3>` FAT32 write/create/overwrite/truncate/0-byte path with dual-FAT synchronization, ATA PIO sector writes (`CACHE FLUSH`), and deterministic injected write-failure rollback (`drivers/fs/fat32.c`, `base/ntos/io/io.c`).
- Added `SYSCALL64_WRITE_FILE`, `SYSCALL64_FS_INJECT_FAIL`, and writable `CreateFileA`/`WriteFile` support in `arch64.c` and `kernel32_pe64.c`.
- Added valid FAT32 `FSInfo` and Backup Boot Sector generation in `tools/mkdisk.py`.
- Added separately compiled `EXTM18.EXE` covering multi-cluster write, `CREATE_ALWAYS` overwrite/truncation, 0-byte file, negative errors, injected write failure, and `--verify-persist` fresh-boot verification.
- Added rootless CI FAT32 inspection (`dosfstools` `fsck.fat -n -v` + `mtools` `mcopy | sha256sum`) and Boot 2 fresh-boot persistence verification.

## v0.2.34 — Milestone 17 Closure & Tightened M18–M21 Roadmap
- Verified Milestone 17 (`EXTM17.EXE`) green in CI across all 13 steps (`0` leaked pages, `0` stale modules, 16/16 negative log mutations rejected, 4 guest logs uploaded under `if: always()`).
- Hardened same-thread recursion during `UNLOADING` in `vmm64.c`/`ldr.c` (`OwnerTid` check returns `STATUS_DLL_INIT_FAILED` immediately instead of spinning on `STATUS_PENDING`).
- Reconciled `VERSION`, `docs/STATUS.md`, `README.md`, and `CHANGELOG.md`, and published `docs/ROADMAP_M18_M21.md` incorporating rootless `dosfstools`/`mtools` FAT32 CI inspection, dual-CR3/PFN-baseline M19 criteria, serial-synced QMP `screendump`/`send-key` Ring 3 `DispatchMessageW` M20 architecture, and unmodified `XXD.EXE` integration in M21.

## [Unreleased] - M44 exFAT Removal / Shelving (2026-12-13 UTC)

### Removed / Changed
- Per project scope decision on `2026-12-12` PST (`2026-12-13` UTC), shelved exFAT integration indefinitely and removed it from the active project in favor of integrating `ext3` at an undetermined future date. Active filesystems are **FAT32** (runtime/user partition) and **ext2** (sole supported bootable root partition).
- Deleted active exFAT implementation, header, and test files: `drivers/fs/exfat.c`, `drivers/fs/m40_selftest.c`, `public/include/apex_exfat.h`, and `tools/host_m40test.c` (zero i386 deletions).
- Removed M40/exFAT wiring from `Makefile`, `base/ntos/init/main64.c`, `tools/verify_qemu_log.sh`, and `.github/workflows/ci.yml` (including the sole `exfatprogs` install step).
- Restricted `public/include/apex_install.h` and `base/setup/install_engine.c` to `APEX_INSTALL_FS_EXT2` as the sole supported root filesystem; any `RootFsType != APEX_INSTALL_FS_EXT2` is rejected pre-write with `STATUS_NOT_SUPPORTED` and zero writes.
- Updated `public/include/apex_gui_installer.h` and `base/setup/gui_installer.c` to remove the exFAT radio button and `*exFAT is Experimental` warning on Disk Select, keeping `ext2` cleanly displayed with Tab/arrow focus halo cycling (`ext2 -> Back -> Next -> Cancel -> ext2`), intact official Paragon logo (`0x9C3D7EE6U`), and verbatim completion text `Files & MBR checked (not boot-tested).`.
- Synced `base/setup/m41_selftest.c` (`unsup_fs=OK`), `base/setup/m42_selftest.c`, `tools/host_m41test.c`, `tools/host_m42test.c`, and `tools/run_m44_qmp.py` (`03_disk_focus_back.png` replacing `03_disk_exfat_selected.png`, verifying Tab and arrow focus cycling on Disk Select).
- Moved `exfat-spec-reference` out of `candidates` into `shelved_components` in `third_party/UPSTREAM_MANIFEST.json` (`12` active candidates remaining), dropped `OWNER_RESOLVED` from `VALID_AUDIT_STATES` in `tools/verify_m31_reuse_controls.py`, and replaced `check_exfat_gate` in `tools/verify_m43_release_audit.py` with the `check_exfat_removed` regression guard (`exfat=SHELVED_REMOVED`, `7/7` negative self-tests).
- Updated active docs (`README.md`, `THIRD_PARTY_LICENSES.md`, `docs/STATUS.md`, `docs/ROADMAP.md`, `docs/FILESYSTEM_NAMESPACE_POLICY.md`, `docs/CI_POLICY.md`, `docs/DOCS_INDEX.md`) and prepended a single italic archive blockquote banner to historical milestone/design docs (`docs/M40_EXFAT_DESIGN.md`, `docs/M40_MILESTONE_REPORT.md`, `docs/M41_INSTALLER_DESIGN.md`, `docs/M41_MILESTONE_REPORT.md`, `docs/M42_GUI_INSTALLER_DESIGN.md`, `docs/M42_MILESTONE_REPORT.md`, `docs/M43_HARDENING_PROVENANCE_REPORT.md`) with bodies preserved verbatim.

## [Unreleased] - M44 exFAT Gate Resolution (Experimental)

### Changed
- On `2026-12-12`, marked `exfat-spec-reference` as `OWNER_RESOLVED` in `third_party/UPSTREAM_MANIFEST.json` (`imported: false`, `decision: "reference"`, `THIRD_PARTY_LICENSES.md` Section 9), set `EXFAT_LICENSE_GATE_RESOLVED` to `1U` with `APEX_EXFAT_STATUS_LABEL = "Experimental"` in `public/include/apex_exfat.h`, and labeled exFAT **`Experimental`** until further notice (not stable).
- Default `ExfatMount(..., FALSE)` now permits read-write mounts on clean volumes without `EXFAT_MOUNT_RW_QUAL_TEST`; explicit read-only mounts (`EXFAT_MOUNT_READ_ONLY` / `read_only = TRUE`) and `VolumeDirty` / `VolumeMediaFail` read-write refusals remain enforced.
- Updated `base/setup/gui_installer.c` so `exFAT` is selectable alongside default `ext2` when `EXFAT_LICENSE_GATE_RESOLVED == 1U` and visibly labeled `Experimental` (`(*) exFAT*` / `( ) exFAT*` radio toggle + `"*exFAT is Experimental (not stable; boot uses ext2)."` note, `"exFAT (Exp)"` on confirmation summary and single-line progress bar). Task D's approved FAT32/ext2 independent boot design is unchanged (exFAT is not a boot-qualified root target).
- Updated `tools/verify_m31_reuse_controls.py` (added `OWNER_RESOLVED` for non-imported entries while retaining strict `VERIFIED` gating for `import`/`adapt`), `tools/verify_m43_release_audit.py` (retains unresolved/blocked gate refusal self-test; reports dynamic `exfat_gate=RESOLVED_EXPERIMENTAL`), `drivers/fs/m40_selftest.c` (`gate=RESOLVED_EXP`), `tools/verify_qemu_log.sh`, `tools/host_m40test.c`, `tools/host_m41test.c`, `base/setup/m42_selftest.c`, `tools/host_m42test.c`, `tools/run_m44_qmp.py`, `docs/STATUS.md`, `docs/ROADMAP.md`, and `docs/FILESYSTEM_NAMESPACE_POLICY.md`.
- Implemented & tested scope: format, clean RW and explicit RO mounts, UTF-16LE BMP on-disk upcase lookup, CRUD, `NoFatChain`->FAT transition, `>4 GiB` sparse host fixture (`5 GiB`), dirty-volume RO fallback, `mkfs.exfat`/`fsck.exfat -n` CI checks, and optional non-boot installer Partition 2 target (no POSIX permissions, ACLs, symlinks, hard links, journaling, or crash safety).

## [Unreleased] - Milestone 43 (0.5.0 Hardening, Provenance & Exact-Media Qualification)

### Added
- Added `tools/verify_m43_release_audit.py` (`--repo-root`, `--elf`, `--self-test` `6/6` negative mutations -> `262/262` total / `253/253` auto) enforcing AMD64 kernel ELF physical end `< 0x00800000` (`g_NextFreePhys` floor), `0` `KeUserModeCallback()` calls, official `Paragon` logo checksum (`0x9C3D7EE6`), ReactOS upstream pin, `THIRD_PARTY_LICENSES.md` coverage (ReactOS, Wine, Qt, exFAT), and `EXFAT_LICENSE_GATE_RESOLVED == 0U` while `exfat-spec-reference` remains `UNRESOLVED`.
- Added `docs/M43_HARDENING_PROVENANCE_REPORT.md` documenting complete `M31`–`M43` provenance and release sign-off items.

### Fixed
- Fixed `.github/workflows/release-candidate.yml` clean double-build step (`Verify M31-T04 clean double-build`) to run `mkdir -p build/rc` after the second `rm -rf build` before writing `build/rc/double_build_sha256.txt` (resolving RC Run #1 failure).

### Changed
- Marked Milestone 42 (`658dfbb`, CI Run #114 `4m 36s` `Success`, `53/53` host/ASan/UBSan + `e2fsck`/`fsck.exfat` + QEMU) Verified in `docs/ROADMAP.md` and `docs/STATUS.md`.
- Wired `Verify M43 hardening, provenance & ELF <8 MiB bound` into `.github/workflows/ci.yml` and `.github/workflows/release-candidate.yml`.
- Held `VERSION` at `0.4.1` (zero auto-tags) pending manual owner sign-off and `v0.5.0` release tag.

## [Unreleased] - Milestone 42 (Graphical Installer & Integrated Acceptance)

### Added
- Implemented original MIT C11 6-page graphical installer wizard (`public/include/apex_gui_installer.h`, `base/setup/gui_installer.c`) over M33 `GdiSurf` + `UserWm` and M41 `InstallRun` / `InstallVerifyBootTarget`, rendering the official `Paragon` logo (`1000427698.jpg` -> `128x128` 2-bit RLE, `FNV1a=0x9C3D7EE6`, `#10713B` green / `#000000` black / `#FFFFFF` white) directly in the installer framebuffer with pixel verification (`GuiInstallerVerifyLogoPixels`).
- Added `tools/host_m42test.c` (`M42-T01`..`T08`, `52/52` checks, `e2fsck -fn` + `fsck.exfat -n`, ASan+UBSan clean, integrated M38 Wine `shlwapi` + M39 Qt Widgets + concurrent native `UserWm` window on installed ext2 root, fault-injection rollback, `0` leaks), `base/setup/m42_selftest.c` (`[M42_GUI_INST_PASS]` + `m42-test`), `tools/verify_qemu_log.sh --m42` & `--m42-self-test` (`6/6` -> `256/256` total / `247/247` auto), `docs/M42_GUI_INSTALLER_DESIGN.md`, and `docs/M42_MILESTONE_REPORT.md`.

### Changed
- Marked Milestone 41 (`63faa49`, CI Run #111 `42/2/0`, `4m 21s`, `29/29` host + `e2fsck` + `fsck.exfat` + QEMU) Verified in `docs/ROADMAP.md` and `docs/STATUS.md`.
- Added M42 ASan+UBSan, `e2fsck`/`fsck.exfat`, and live QEMU `[M42_GUI_INST_PASS]` verification step to `.github/workflows/ci.yml`.
- Held `VERSION` at `0.4.1` so M30.1 release-bundle qualification remains green until M43 `0.5.0` release qualification.

## [Unreleased] - Milestone 41 (Installation Engine & Independent Boot)

### Added
- Implemented original MIT C11 installation engine and independent boot verifier (`public/include/apex_install.h`, `base/setup/install_engine.c`) using `APEX_PART_SLICE` over M34 `ext2.c` and M40 `exfat.c`: MBR partitioning (`0x0C` FAT32 active boot + `0x83` ext2 default / `0x07` exFAT optional data), signed `APEX_BOOT_CONFIG`, atomic boot-activation commit, wipe confirmation safety gate, fault-injection rollback, and reinstall generation tracking.
- Embedded official `Paragon` installer logo (`1000427698.jpg` split green `#10713B` / black `#000000` white-silhouette chimp with glasses & cigarette + `Paragon` wordmark) as `128x128` 4-color RLE C asset (`public/include/apex_installer_logo.h`, `base/setup/installer_logo.c`, `1,717` B, `FNV1a=0x9C3D7EE6`), wired into `base/setup/oobe_gui.c` and deployed to `/apex/brand/apex_logo.rle`.
- Added `tools/host_m41test.c` (`M41-T01`..`T10`, `e2fsck -fn` + `fsck.exfat -n`, ASan+UBSan clean, `0` leaks), `base/setup/m41_selftest.c` (`[M41_INSTALL_PASS]` + `m41-test`), `tools/verify_qemu_log.sh --m41` & `--m41-self-test` (`6/6` -> `250/250` total / `241/241` auto), `docs/M41_INSTALLER_DESIGN.md`, and `docs/M41_MILESTONE_REPORT.md`.

### Changed
- Marked Milestone 40 (`56d88af`, CI `41/2/0`, `4m 40s`, `59/59` host+`exfatprogs`) Verified in `docs/ROADMAP.md` and `docs/STATUS.md`.
- Added M41 ASan+UBSan, `e2fsck`/`fsck.exfat`, and live QEMU `[M41_INSTALL_PASS]` verification step to `.github/workflows/ci.yml`.
- Held `VERSION` at `0.4.1` so M30.1 release-bundle qualification remains green during `0.5.0` work-order milestones.

## [Unreleased] - Milestone 40 (exFAT Volume Support)

### Added
- Implemented original MIT C11 exFAT volume support (`public/include/apex_exfat.h`, `drivers/fs/exfat.c`) over M34's existing 64-bit `APEX_BLOCK_DEV` without modifying or reopening M34 `ext2.c` or `fat32.c`: boot/upcase/entry-set checksums, allocation bitmap, on-disk UTF-16LE upcase table lookup, `NoFatChain` contiguous allocation + FAT-chained transition, `VolumeDirty` handling, >4 GiB 64-bit file sizes, and `EXFAT_LICENSE_GATE_RESOLVED = 0` RO-default safety gate.
- Added `tools/host_m40test.c` (`M40-T01`..`T12`, sparse 5 GiB >4 GiB test, ASan+UBSan clean, `0` leaked bytes, live `mkfs.exfat`/`fsck.exfat -n` verification in CI), `drivers/fs/m40_selftest.c` (`[M40_EXFAT_PASS]` + `m40-test` serial command, `< 4 KiB` stack), `tools/verify_qemu_log.sh --m40` & `--m40-self-test` (`6/6` -> `244/244` total / `235/235` auto), `docs/M40_EXFAT_DESIGN.md`, `docs/M40_MILESTONE_REPORT.md`, and `docs/FILESYSTEM_NAMESPACE_POLICY.md` Section 8.

### Changed
- Recorded `exfat-spec-reference` in `third_party/UPSTREAM_MANIFEST.json` (`decision: reference`, `license_audit_status: UNRESOLVED`, `imported: false`) and `THIRD_PARTY_LICENSES.md` Section 9; Linux `fs/exfat/` (GPL-2.0) was not read and not imported.
- Marked Milestone 39 (`cc56ca9`, CI `40/2/0`, `4m 39s`, `186/186` host+PE32+) Verified in `docs/ROADMAP.md` and `docs/STATUS.md`.
- Added M40 ASan+UBSan, `exfatprogs` (`mkfs.exfat`/`fsck.exfat -n`), and live QEMU `[M40_EXFAT_PASS]` verification step to `.github/workflows/ci.yml`.
- Held `VERSION` at `0.4.1` so M30.1 release-bundle qualification remains green during `0.5.0` work-order milestones.

## [Unreleased] - Milestone 39 (Qt Widgets Application Qualification)

### Added
- Implemented original MIT scoped Qt Widgets qualification layer (`public/include/apex_qt_m39.h`, `lib/apex_compat/qt_widgets_m39.c`) and reproducible MinGW-w64 PE32+ binaries (`apps/ext_compat/qwindows_m39.c` -> `QWINDOWS.DLL`, `apps/ext_compat/apexqt_m39.c` -> `APEXQT.EXE`) exercising M33 GDI/USER (`gdi_surf.c`, `user_wm.c`), M34 writable `ext2` (`ext2.c`), and M38 PE32+ verification across `M39-T01`..`T08`.
- Added `tools/host_m39test.c` (`176/176` checks + `--check-pe` live PE32+ check + `e2fsck -fn`, ASan+UBSan clean, `0` leaked resources), `lib/apex_compat/m39_selftest.c` (`[M39_QT_PASS]` + `m39-test` serial command, `< 4 KiB` stack per frame), `tools/verify_qemu_log.sh --m39` & `--m39-self-test` (`6/6` negative mutations -> `238/238` total / `229/229` auto), `docs/M39_QT_QUALIFICATION_DESIGN.md`, and `docs/M39_MILESTONE_REPORT.md`.

### Changed
- Recorded `qt-widgets-target` (upstream prebuilt LGPL-3.0 Qt 5.15 LTS bundle) as `VERIFIED` / `defer` in `third_party/UPSTREAM_MANIFEST.json` and `THIRD_PARTY_LICENSES.md`, honestly reporting the Paragon-native `QWINDOWS.DLL` + `APEXQT.EXE` qualification harness as a scope change while keeping upstream `Qt5Core`/`Qt5Gui`/`Qt5Widgets`/`Qt5Network` marked `status=proposed` in `mergedcomponents/wine_tier_manifest.inf`.
- Marked Milestone 38 (`15dea85`, CI `39/2/0`, `4m 28s`, `57/57` host+PE32+) Verified in `docs/ROADMAP.md` and `docs/STATUS.md`.
- Added M39 ASan+UBSan, PE32+ export/import audit, `ext2` round-trip, and live QEMU `[M39_QT_PASS]` verification step to `.github/workflows/ci.yml`.
- Held `VERSION` at `0.4.1` so M30.1 release-bundle qualification remains green during `0.5.0` work-order milestones.

## [Unreleased] - Milestone 38 (Exercised Wine DLL Integration)

### Added
- Implemented original MIT C11 Win32/Wine-interface contracts for `shlwapi.dll` (path manipulation, canonicalization, wildcard matching, case-insensitive string search, integer parsing) and `version.dll` (`VS_VERSIONINFO`/`VS_FIXEDFILEINFO` binary resource parser, `StringFileInfo` UTF-16LE lookup, `VarFileInfo\Translation`, `VerLanguageNameA`) in `public/include/apex_wine_m38.h` and `lib/apex_compat/wine_dll_m38.c`.
- Added reproducible standalone MinGW-w64 PE32+ DLL sources (`apps/ext_compat/shlwapi_m38.c` -> `SHLWAPI.DLL`, `apps/ext_compat/version_m38.c` -> `VERSION.DLL`) with zero Linux/POSIX/libwine runtime dependencies, staged onto `apex_disk64.img`.
- Added `tools/host_m38test.c` (`47/47` `M38-T01`..`T10` checks + `--check-pe` live PE32+ export/import verification, ASan+UBSan clean, `0` leaked bytes), `lib/apex_compat/m38_selftest.c` (`[M38_WINE_PASS]` + `m38-test` serial command, `< 4 KiB` stack per frame), `tools/verify_qemu_log.sh --m38` & `--m38-self-test` (`6/6` negative mutations -> `232/232` total / `223/223` auto), `docs/M38_WINE_DLL_DESIGN.md`, and `docs/M38_MILESTONE_REPORT.md`.

### Changed
- Upgraded `mergedcomponents/wine_tier_manifest.inf` and `tools/stage_compat_runtime.py` to enforce explicit qualification states (`proposed`, `built`, `staged`, `runtime-qualified`) and honest provenance labels (`original`, `proposed-upstream`); only `shlwapi.dll` and `version.dll` are marked `runtime-qualified` while the remaining 14 Wine-tier DLLs stay `proposed`.
- Recorded `wine-dll-candidates` as `VERIFIED` / `reference` in `third_party/UPSTREAM_MANIFEST.json` and documented the M38 audit in `THIRD_PARTY_LICENSES.md`.
- Marked Milestone 37 (`7d0243e`, CI `38/2/0`, `4m 32s`) Verified and updated `docs/ROADMAP.md` to the revised `M38`-`M43` schedule (inserting new `M40` exFAT volume support).
- Added M38 ASan+UBSan, PE32+ export/import audit, manifest check, and live QEMU `[M38_WINE_PASS]` verification step to `.github/workflows/ci.yml`.
- Held `VERSION` at `0.4.1` so M30.1 release-bundle qualification remains green during `0.5.0` work-order milestones.

## [Unreleased] - Milestone 37 (Basic Full-Duplex Audio)

### Added
- Implemented clean-room MIT Intel ICH AC'97 full-duplex audio controller and saturating 4-stream PCM mixer (`public/include/apex_audio_m37.h`, `drivers/audio/ac97_audio.c`): 32-entry NABM TX/RX Buffer Descriptor Lists, Variable Rate Audio (`8000`..`48000 Hz`), `S16_LE`/`U8` mono/stereo format validation and mono-to-stereo up-mix, simultaneous full-duplex `WaveOut`/`WaveIn` loopback, per-stream and master volume/mute attenuation, and XRUN (underrun silence / overrun drop) recovery.
- Added `tools/host_m37test.c` (`41/41` `M37-T01`..`T10` checks, ASan+UBSan clean, `0` leaked bytes), `drivers/audio/m37_selftest.c` (`[M37_AUDIO_PASS]` + `m37-test` serial command, `< 4 KiB` stack per frame), `tools/verify_qemu_log.sh --m37` & `--m37-self-test` (`6/6` negative mutations -> `226/226` total / `217/217` auto), `docs/M37_AUDIO_FULL_DUPLEX_DESIGN.md`, and `docs/M37_MILESTONE_REPORT.md`.

### Changed
- Marked Milestone 36 (`6167ae8`, CI `37/2/0`, `5m 5s`) Verified in `docs/ROADMAP.md` and `docs/STATUS.md`; audited `ros-ac97-audio` as `VERIFIED`/`reference` in `third_party/UPSTREAM_MANIFEST.json`.
- Added M37 ASan+UBSan and live QEMU `[M37_AUDIO_PASS]` verification step to `.github/workflows/ci.yml`.
- Held `VERSION` at `0.4.1` so M30.1 release-bundle qualification remains green during `0.5.0` work-order milestones.

## [Unreleased] - Milestone 36 (Network Driver Path & Application Sockets)

### Added
- Implemented clean-room MIT Intel e1000 64-bit DMA ring engine, IPv4/ARP/ICMP/DHCPv4/DNS protocol stack, and BSD/Winsock-style UDP & TCP application socket layer (`public/include/apex_net_m36.h`, `net/tcpip/net_stack_m36.c`): native 64-bit TX/RX descriptors, RFC 826 ARP request/reply + cache, RFC 1071 IPv4/ICMP Echo, RFC 2131 DHCPv4 4-way lease exchange, RFC 1035 DNS wire codec + cache, UDP datagrams, full TCP 3-way handshake + stream + FIN/RST teardown, and `NetSockPoll` readiness multiplexing.
- Added `tools/host_m36test.c` (`61/61` `M36-T01`..`T10` checks, ASan+UBSan clean, `0` leaked bytes), `net/tcpip/m36_selftest.c` (`[M36_NET_PASS]` + `m36-test` serial command, `< 4 KiB` stack per frame), `tools/verify_qemu_log.sh --m36` & `--m36-self-test` (`6/6` negative mutations -> `220/220` total / `211/211` auto), `docs/M36_NETWORK_SOCKETS_DESIGN.md`, and `docs/M36_MILESTONE_REPORT.md`.

### Changed
- Marked Milestone 35 (`67c851b`, CI `36/2/0`, `4m 35s`) Verified in `docs/ROADMAP.md` and `docs/STATUS.md`; audited `ros-e1000`, `ros-rtl8139`, and `ros-lwip` as `VERIFIED`/`reference` in `third_party/UPSTREAM_MANIFEST.json`.
- Added M36 ASan+UBSan and live QEMU `[M36_NET_PASS]` verification step to `.github/workflows/ci.yml`.
- Held `VERSION` at `0.4.1` so M30.1 release-bundle qualification remains green during `0.5.0` work-order milestones.

## [Unreleased] - Milestone 35 (Runtime, Loader & Configuration Contracts)

### Added
- Implemented clean-room MIT runtime, loader, and configuration contracts (`public/include/apex_rt_cfg.h`, `lib/apex_rt/rt_cfg.c`): case-insensitive Process Environment Block (`APEX_ENV_BLOCK`, `%VAR%` expansion, clone), 64-slot Per-Thread TLS (`APEX_TLS_TABLE`), Win32 command-line parser (`RtSplitCommandLine`) and canonical path normalizer (`RtNormalizePath`), deterministic DLL search-order resolver (`LdrResolveDllSearchPath` with KnownDLLs and `LdrResolveApiSet`), dependency DAG init/detach planner with cycle detection (`LdrPlanInitOrder`), SxS assembly matcher (`LdrMatchSxsAssembly`), and writable hierarchical Registry (`APEX_REG_STORE`) with auto-created parent keys, `EXPAND_SZ` expansion, pool-backed transaction rollback/commit, and CRC32-verified `APX2` binary hive persistence.
- Added `tools/host_m35test.c` (`80/80` `M35-T01`..`T10` checks, ASan+UBSan clean, `0` leaked bytes), `lib/apex_rt/m35_selftest.c` (`[M35_RTCFG_PASS]` + `m35-test` serial command), `tools/verify_qemu_log.sh --m35` & `--m35-self-test` (`6/6` negative mutations -> `214/214` total / `205/205` auto), `docs/M35_RUNTIME_LOADER_CFG_DESIGN.md`, and `docs/M35_MILESTONE_REPORT.md`.

### Changed
- Marked Milestone 34 (`0b322de`, CI `35/2/0`, `3m 51s`) Verified in `docs/ROADMAP.md` and `docs/STATUS.md`; updated `third_party/UPSTREAM_MANIFEST.json` to `M35`.
- Added M35 ASan+UBSan and live QEMU `[M35_RTCFG_PASS]` verification step to `.github/workflows/ci.yml`.
- Held `VERSION` at `0.4.1` so M30.1 release-bundle qualification remains green during `0.5.0` work-order milestones.

## [Unreleased] - Milestone 34 (Storage Integration & Writable ext2 > 4 GiB)

### Added
- Implemented clean-room MIT 64-bit block device abstraction (`APEX_BLOCK_DEV`) and writable `ext2` revision 1 filesystem driver (`public/include/apex_ext2.h`, `drivers/fs/ext2.c`): 1K/2K/4K blocks, direct + single/double/triple-indirect block trees, sparse holes, `> 4 GiB` regular files (`EXT2_FEATURE_RO_COMPAT_LARGE_FILE` + `i_size_high`), full directory/file lifecycle (`Mkdir`, `Rmdir`, `CreateFile`, `Unlink`, `Read`, `Write`, `Truncate`, `ReadDir`, `Stat`, `Sync`), and write-fault error handling.
- Added `tools/host_m34test.c` (`56/56` `M34-T01`..`T11` checks, ASan+UBSan clean, real `mke2fs -t ext2 -b 4096` + `> 4 GiB` file + `e2fsck -fn` `0` errors), `drivers/fs/m34_selftest.c` (`[M34_EXT2_PASS]` + `m34-test` serial command), `tools/verify_qemu_log.sh --m34` & `--m34-self-test` (`6/6` negative mutations -> `208/208` total / `199/199` auto), `docs/M34_STORAGE_EXT2_DESIGN.md`, and `docs/M34_MILESTONE_REPORT.md`.

### Changed
- Updated `third_party/UPSTREAM_MANIFEST.json` (`ros-ext2fs` `VERIFIED`/`reference` clean-room MIT).
- Added M34 ASan+UBSan, `e2fsck -fn` oracle, and live QEMU `[M34_EXT2_PASS]` verification step to `.github/workflows/ci.yml`.
- Held `VERSION` at `0.4.1` so M30.1 release-bundle qualification remains green during `0.5.0` work-order milestones.

## [Unreleased] - Milestone 33 (GDI/USER & Software Display Foundation)

### Added
- Implemented clean-room MIT shared GDI/USER and software display foundation (`public/include/apex_gdi_user.h`, `windows/core/gdi_surf.c`, `windows/core/user_wm.c`): display mode enumeration/validation (`800x600`, `1024x768`, `1280x720` x 32-bpp), refcounted software surfaces, multi-rect `APEX_REGION` with 4-band occlusion subtraction, 9 NT ROP3 modes with 4-direction overlap-safe `GdiSurfBitBlt`, `GdiSurfStretchBlt`, `GdiSurfAlphaBlend`, Bresenham lines, dirty-rect coalescing & partial present, hierarchical `USER_WND` Z-order/visibility clipping, hit-testing, focus/capture routing, `WM_PAINT` synthesis, `WM_TIMER` coalescing, and bounded queue backpressure.
- Added `tools/host_m33test.c` (`70/70` `M33-T01`..`T12` checks, ASan+UBSan clean, `0` leaks), `windows/core/m33_selftest.c` (`[M33_GFX_PASS]` + `m33-test` serial command), `tools/verify_qemu_log.sh --m33` & `--m33-self-test` (`6/6` negative mutations -> `202/202` total / `193/193` auto), `docs/M33_GDI_USER_DESIGN.md`, and `docs/M33_MILESTONE_REPORT.md`.

### Changed
- Recorded verified M32 CI baseline (`a65c425`, `33/2/0`, `4m 15s`) and updated `third_party/UPSTREAM_MANIFEST.json` (`ros-win32ss-gdi` VERIFIED/reference clean-room MIT, `ros-freetype` VERIFIED/defer to M38/M39).
- Added M33 ASan+UBSan and live QEMU `[M33_GFX_PASS]` verification step to `.github/workflows/ci.yml`.
- Held `VERSION` at `0.4.1` so M30.1 release-bundle qualification remains green during `0.5.0` work-order milestones.

## [Unreleased] - Milestone 32 (Shared NT Driver Foundation & ReactOS null.c Proof Port)

### Added
- Implemented shared NT-oriented driver foundation across all 9 infrastructure areas: IRQL assertions, `FAST_MUTEX`, `ERESOURCE`, 2 MiB coalescing tagged pool, Object Manager handle ACL enforcement (`ObReferenceObjectByHandleWithAccess`), IRP cancel spinlock + double-completion guard + `IO_REMOVE_LOCK` + `IoLoadDriver` rollback, 64-bit `MDL`, shared IRQ0-15 `KINTERRUPT` + `KDPC` + `IO_WORKITEM`, PCI bus scanner + `CM_RESOURCE_LIST`, and `MmMapIoSpace` (`PCD|PWT|NX`) + 64-bit `DMA_ADAPTER`/SGL.
- Imported unmodified 217-line ReactOS `drivers/base/null/null.c` (`9425bc517909906e8299c99653e2558c618a48bd`, `GPL-2.0-or-later`, SHA-256 `56bfca7c575bfa800ad24ebea44ecb01a6823ca8543664344c5f0ebfeca17535`) under `third_party/imported/ros-null-drv/` with `NOTICE.txt` and `public/include/ddk/wdm.h`.
- Added `tools/host_m32test.c` (`68/68` `M32-T01`..`T26` checks, ASan+UBSan clean), `base/ntos/io/m32_selftest.c` (`[M32_DRV_PASS]`), `tools/verify_qemu_log.sh --m32` & `--m32-self-test` (`6/6` negative mutations, raising total to `196/196`), `docs/M32_DRIVER_FOUNDATION_DESIGN.md`, and `docs/M32_MILESTONE_REPORT.md`.

### Changed
- Updated `third_party/UPSTREAM_MANIFEST.json` (`ros-null-drv` VERIFIED/imported, `ros-remlock` VERIFIED/reference, `ros-beep-drv` VERIFIED/deferred) and `THIRD_PARTY_LICENSES.md`.
- Added M32 ASan+UBSan and live QEMU `[M32_DRV_PASS]` verification step to `.github/workflows/ci.yml`.
- Held `VERSION` at `0.4.1` so M30.1 release-bundle qualification remains green during `0.5.0` work-order milestones.

## [Unreleased] - Milestone 31 (Baseline, CI Tiers & Reuse Controls)

### Added
- Pinned ReactOS upstream reference revision `9425bc517909906e8299c99653e2558c618a48bd` in `third_party/UPSTREAM_MANIFEST.json` (`5` active verified third-party dependencies, `12` M32-M39 candidates gated pending exact-commit license-header audit).
- Added `tools/verify_m31_reuse_controls.py` (`8/8` negative self-tests, raising repository total to **`190/190`**: `181/181` automatic + `9/9` manual i386) and `tools/fetch_reactos_pin.sh` (sparse checkout & license header extractor).
- Added 3-tier CI workflows: `.github/workflows/nightly.yml` (daily `07:00 UTC` + manual, incl. `M31-T04` clean double-build SHA-256 verification) and `.github/workflows/release-candidate.yml` (manual exact-media qualification, never auto-tags).
- Added M31 engineering documentation: `docs/REUSE_POLICY.md`, `docs/UPSTREAM_INVENTORY.md`, `docs/INFRA_INVENTORY_M31.md`, `docs/QUALIFICATION_PROFILES.md`, and `docs/M31_BASELINE_REPORT.md`.

### Changed
- Synced `docs/ROADMAP.md` (`M31`-`M42` `0.5.0` ReactOS-first work order + M41.4 mascot preservation rule), `docs/CI_POLICY.md` (3-tier CI matrix + `M31-T03` test registry), `docs/STATUS.md`, `docs/RELEASE_NOTES_v0.4.1.md` (verified CI Run #94 `8853b08` SHA-256 digests), `docs/DOCS_INDEX.md`, and `README.md`.
- Added `Verify M31 reuse controls & manifest` gate to `.github/workflows/ci.yml` and updated coverage summary to `190/190` negative self-tests.
- Intentionally held `VERSION` at `0.4.1` with zero `.c`/`.h`/`.S`/`Makefile` changes pending maintainer decision on tagging `v0.4.1` at `8853b08` before bumping to `0.4.2`.

## [0.4.1] - 2026-12-06 (Interactive Desktop Polish Candidate -- Untagged)

### Milestone 30.1 -- Planned Roadmap Deviation (Before Milestone 31 CI Tier Restructuring)

- **Preceding qualified `v0.4.0` baseline (commit `26a8cb7`, CI Run #93):** Verified green (`31` passed, `2` skipped optional `workflow_dispatch` i386/freeze-tag steps, `0` failed; job `3m 47s`, workflow `3m 51s`; M30 step `25s`; `9` artifacts including `11.5 MB` `m30-release-bundle`) after double-buffering all built-in apps and IRQ-locking `ps2_input.c` following manual `M30-T12` Android/AVNC testing. Independent `M30-T03` archival verification of `SEASONINREVERSES/paragon-os-i386` tag `i386-freeze-v0.2.38c` -> `42b154ea93884e05ad7ede6e60aeb91dc2568467` passed.
- **PS/2 modifier tracking & system key combos (`drivers/input/ps2_input.c`, `shell/desktop.c`, `base/ntos/ke/amd64/arch64.c`, `apps/`):** Full left/right make & break tracking for `Shift`, `Ctrl`, `Alt`, `Super`/`Win` (`0xE0 0x5B`/`0x5C`), and autorepeat-guarded `CapsLock` toggle; US QWERTY shifted character table (`g_ScancodeShiftTable`); `F1`-`F12` (`0x70`-`0x7B`) and `Menu`/`Apps` (`0xE0 0x5D`) decoding; IRQ-safe `Ps2PopKeyEventEx`, `Ps2GetModifiers`, `Ps2HasSecureAttention`, `Ps2ConsumeSecureAttention`, and `Ps2PopLegacyAppKey` (`Ps2PopKeyEvent` preserved). Wired `Win`/`Ctrl+Esc` (Start menu), `Alt+Tab` (`Win32kCycleActiveWindow()` for desktop shell windows), `Alt+F4` (close shell window, exit modal built-in app, or post `WM_CLOSE` to focused external PE32+ app), `Ctrl+Alt+Del` (`AppRunSecurityDialog()` or `WM_CLOSE` inside PE32+ apps), `Shift+F10`/`Menu` (desktop context menu), and `Esc` menu dismiss.
- **Double-buffered desktop right-click context menu (`windows/core/win32k.c`, `shell/desktop.c`):** `176x164` 6-item popup composited inside `Win32kCompositeDesktop()` and auto-clamped to `800x570` (`Doc Studio (PE64)`, `Clock & Date`, `Control Panel`, `Next Wallpaper`, `Toggle Grid`, `Refresh Desktop`).
- **Live MC146818 CMOS RTC Clock app & taskbar chip (`apps/clock_app.c`, `windows/core/win32k.c`, `base/ntos/init/main64.c`, `Makefile`):** Integer-only (zero SSE/float) CMOS RTC reader (`0x70`/`0x71`, bounded UIP wait, double-read consistency, BCD/binary, 12h->24h, century `0x32`, Sakamoto weekday), analog clock face (60-entry fixed-point `sin`/`cos` LUT), digital `HH:MM:SS UTC` + `YYYY-MM-DD (Day)`, `12H/24H` toggle (`T`), PIT stopwatch (`Space`/`R`), uptime readout, ACPI `AppRunSecurityDialog()`, clickable release-mode taskbar `HH:MM` UTC chip (regression-mode taskbar left pixel-identical for M20-M28 QMP baselines), and `clock` serial shell command. Compiled cleanly on both AMD64 (`49` sources: `45` C + `4` ASM) and deprecated i386 build-smoke targets.
- **Qualification, publishing & roadmap docs (`tools/`, `docs/`):** Bumped `VERSION` and headers to `0.4.1`; extended `tools/run_m30_qualification.py` Boot 1 with live QMP checks for context menu, Clock app, `Alt+F4`, `Alt+Tab`, `Win`/`Ctrl+Esc`, `Ctrl+Alt+Del` -> `Esc`, and Boot 4 `clock` command; extended `tools/verify_qemu_log.sh --m30-self-test` to `12/12` (`182/182` total repo self-tests: `173/173` automatic + `9/9` manual i386); added `tools/publish_v041_release.sh` (keeping `tools/publish_v040_release.sh` intact) and `docs/RELEASE_NOTES_v0.4.1.md`; updated `docs/ROADMAP.md` to record M30.1 as a planned deviation before M31. Hard invariants unchanged (`331` DLL exports, `GDI32.DLL` strictly `2` sections, zero `KeUserModeCallback`, zero i386 deletions, zero upstream utility patches, M29 sentinel `978576E4` untouched).

## [0.4.0] - 2026-12-06 (Release Candidate -- Untagged)

### Milestone 30 -- v0.4.0 Release Polish, Presentation, Packaging & Closeout (AMD64 Developer Preview)

- **Milestone 29 baseline closure (`v0.4.0-rc1`, commit `1a9725d`, CI Run #91):** Verified green (`28` passed, `2` skipped optional `workflow_dispatch` i386/freeze-tag steps, `0` failed; job `3m 35s`, workflow `3m 40s`; `15` audited PE32+ images / `648` imports resolved cleanly; `331` unique DLL exports unchanged; `fsck.fat -n` clean `75 files, 457/3828 clusters`; `EXTM29` sentinel `64 B` CRC-32 `978576E4`, `7/7` temp files absent, `0` kernel leaks; `7` uploaded artifacts including `m29-release-hardening-artifacts` `7.66 KB`).
- **M30-D03 Interactive release boot & diagnostic path (`base/ntos/init/main64.c`):** Added `parse_multiboot_cmdline64()` supporting `apex_mode=release` (non-destructive read-only ATA + FAT32 + `SYSTEM.HIV` mount, `10`-file runtime presence check, `PIT 200 Hz`, zero-delay static splash, automatic desktop entry without QMP intervention or destructive regression workloads, plus headless serial fallback `[RELEASE64] VIDEO_FALLBACK=headless` / `[RELEASE64] SERIAL_FALLBACK_READY`), `apex_mode=diag` (read-only runtime check direct to `[RELEASE64] DIAGNOSTIC_SHELL_READY version=0.4.0` serial shell), and default/`apex_mode=test` (preserving the full M1-M29 regression boot). Added `version`, `release-check`, and `gui-release` shell commands; set `g_BootAllTestsPass64 = (disk_ok && miss_cnt == 0U)` so `ci-exit` returns `33` when healthy and `35` when runtime files are missing.
- **M30-D04 / M30-D05 Honest setup, branding & zero-delay splash (`windows/core/splash.c`, `base/setup/oobe_gui.c`, `windows/core/win32k.c`, `shell/desktop.c`, `apps/`):** Bypassed prototype OOBE and Winlogon on the release boot path, cleared the hardcoded `APEX2003` prototype password prompt, relabeled retained OOBE steps as simulated/prototype, and disabled Control Panel OOBE re-run in release mode. Removed artificial splash delay and simulated progress stages in favor of a zero-delay static `PARAGON OS V0.4.0` / `AMD64 DEVELOPER PREVIEW` card with headless no-op fallback. Replaced stale `MONOLITH`/`Dual-Arch`/`0.2`/`0.3.3`/`Qt 5.15`/`Wine`/`RTL8139` strings across release-facing desktop, Start menu, Settings, and demo apps; exposed `PARAGON OS v0.4.0` taskbar badge and `About v0.4.0` tab (`AppRunSettingsTab(4)`). Bumped `VERSION` and version headers to `0.4.0`.
- **M30-D06 / M30-D09 VM release bundle & exact-media qualification (`tools/`):** Added `--readme-file` to `tools/mkdisk.py`; added `tools/build_release_bundle.py` (3-entry GRUB2 ISO with hotkeys `r`/`d`/`t`, pristine `16 MiB` FAT32 template, rootless `fsck.fat -n`, space-path-safe `launch-apex-os.sh` with separate writable working disk and `--reset-disk --force` guard, `launch-apex-os.bat` marked untested on Windows in CI, `QUICKSTART.md`, `LICENSE`, `THIRD_PARTY_LICENSES.md`, `NOTICES.txt`, `MANIFEST.json` with release-vs-regression disk diff, `SHA256SUMS`, `.tar.gz`, `.zip`, standalone ISO/template sidecars, `apex-os-v0.4.0-SHA256SUMS.txt`; `9/9` `--self-test`), `tools/run_m30_qualification.py` (extracts bundle into a path with spaces, verifies `.tar.gz`/`.zip` parity & `7/7` launcher safety checks, runs 4 QEMU boots covering default release + `About v0.4.0` + **APEX DOC STUDIO** save `v040ok`, cold-reboot reopen + `fsck.fat -n`/CRC-32/gunzip oracle, missing `EXTM28.EXE` headless failure `rc=35`, and GRUB `d` diagnostic zero-write boot `rc=33`, confirms pristine template SHA-256 unchanged; `6/6` `--self-test`), `tools/publish_v040_release.sh` (enforces `M30-T03` archive verification and `M30-T14` post-publish SHA-256 re-download parity), and `tools/verify_qemu_log.sh` `--m30` / `--m30-self-test` (`10/10` negative mutations; **`180/180`** total negative self-tests: **`171/171`** automatic on `main` + `9/9` manual i386).
- **M30-D07 / M30-D08 Documentation suite & closeout boundaries:** Added `docs/ARCHITECTURE.md`, `docs/QUICKSTART.md`, `docs/RELEASE_PROCESS.md`, `docs/RELEASE_CHECKLIST_v0.4.0.md` (`M30-T01`-`M30-T14`), `docs/TROUBLESHOOTING.md`, and `docs/DOCS_INDEX.md`; updated `README.md`, `docs/STATUS.md`, `docs/ROADMAP.md` (with planned M31 CI tier restructuring), `docs/RELEASE_NOTES_v0.4.0.md`, `docs/CI_POLICY.md`, `docs/I386_FREEZE_BASELINE.md`, and `docs/RELEASE_HARDENING_M29_POLICY.md`. Zero new DLL exports (`331` unchanged), `GDI32.DLL` strictly `2` PE sections, zero `KeUserModeCallback`, zero i386 source deletions, zero upstream utility patches. Final `v0.4.0` Git tag and GitHub **prerelease** await green M30 CI, independent `M30-T03` verification of `SEASONINREVERSES/paragon-os-i386`, and `M30-T12` walkthrough.

## [0.4.0-rc1] - 2026-12-06

### Milestone 29 -- AMD64 Release Hardening, i386 Preservation Fork & Compatibility Roadmap (Release Candidate 1)

- **Milestone 28 closure (`v0.3.5-m28`, commit `4421aa4`, CI Run #87):** Closed green (`26` passed, `2` skipped optional `workflow_dispatch` i386/freeze-tag steps, `0` failed; job `3m 5s`, workflow `3m 8s`; `13` audited PE32+ images / `583` imports; `fsck.fat` clean `77 files, 450/3828 clusters`, `13.20 MiB` free; `6` artifacts including `m28` `438 KB`). Retained the full M28 **APEX DOC STUDIO** (`\APEX\EXTM28.EXE`) desktop workflow as a required `v0.4.0` release acceptance gate. Bumped `VERSION` and boot banners to `0.4.0-rc1`.
- **Negative-path & lifecycle hardening (`EXTM29.EXE` + `EXTM29L.EXE`):** Standardized `STATUS_ACCESS_VIOLATION` (`998`) vs `STATUS_INVALID_PARAMETER` (`87`) across pipe/open/fs/find paths in `base/ntos/ke/amd64/arch64.c`; removed early Ring 3 `lpPath[0] == '\0'` dereferences in `9` path wrappers in `base/subsys/kernel32_pe64.c` (keeping `!lpPath`); added `extm29` and `extm29-persist` serial commands in `base/ntos/init/main64.c` with full pre/post resource & page leak accounting. Added `apps/ext_compat/ext_m29.c` (`Groups 1-6` + `--verify-persist`) and `apps/ext_compat/ext_m29l.c` (`--leak` exit `7` & `--fault` `0xC0000005`). **Zero new DLL exports (`331` unique unchanged)**, `GDI32.DLL` strictly `2` PE sections (`.text` + `.edata`), zero `KeUserModeCallback`, zero upstream utility patches, **`15` PE32+ images** audited by `tools/check_pe64_imports.py`.
- **Dual-boot hardening harness & oracle verification:** Added `tools/run_m29_hardening.py` (Boot 1 `extm29`, Boot 2 `extm29-persist`, rootless `fsck.fat -n`, `mcopy`/`mdir` sentinel `64 B` CRC-32 `978576E4` + `7` temp files absent, `6/6` `--self-test`) and extended `tools/verify_qemu_log.sh` with `--m29` and `--m29-self-test` (`10/10` mutations; **`155/155`** total negative self-tests: `146/146` automatic on `main` + `9/9` i386 manual dispatch).
- **Formal i386 deprecation & archival preservation export:** Formally deprecated the standalone i386 (`x86-32`) kernel on `main` (AMD64 is now the sole actively developed kernel target). Added `tools/export_i386_preservation_repo.sh` using strict-ancestry `git bundle` export rooted at annotated tag `i386-freeze-v0.2.38c` (commit `42b154ea93884e05ad7ede6e60aeb91dc2568467`, Run #69) so zero post-freeze commits leak into the separate **archival** repository (`SEASONINREVERSES/paragon-os-i386`, pending publication). Original preservation refs retained on `main`; zero i386 source files deleted.
- **Refreshed shared-code audit, CI transition & PE32 compatibility roadmap:** Refreshed `docs/I386_SHARED_CODE_AUDIT.md` into `4` buckets (`B1`-`B4`) with explicit keep/remove/defer decisions retaining `public/include/apex_pe.h`, `base/ntos/mm/pe.c`, `tools/host_pe32test.c`, `tools/mkpe32.py`, and `-m32` host tests. Finalized Option 2 CI transition in `docs/CI_POLICY.md` with post-`v0.4.0` retirement criteria. Published `docs/RELEASE_HARDENING_M29_POLICY.md`, `docs/PE32_ON_AMD64_COMPATIBILITY_PLAN.md` (working PE32 execution is explicitly **not** a `v0.4.0` release requirement), and `docs/RELEASE_NOTES_v0.4.0.md` (RC1 draft), and aligned `4`-tier support tables across `README.md`, `docs/STATUS.md`, `docs/ROADMAP.md`, `docs/I386_FREEZE_BASELINE.md`, and `docs/EXTERNAL_COMPATIBILITY_TARGET.md`. Final `v0.4.0` tag awaits green RC1 CI and published preservation repository URL.

## [0.3.5-m28] - 2026-12-05

### Milestone 28 -- Desktop-Launched External App Workflow & i386 CI Checkpoint
- **M27 verified green & closed (`v0.3.4-m27`, commit `eaffab9`, CI Run #84):** `25` passed, `1` skipped optional manual-dispatch freeze-tag check, `0` failed (`3m 53s` workflow / `3m 49s` job, Step 21 M27 oracle `6s`; `12` PE32+ images / `540` imports; `11/11` guest FAT32 artifacts matching native host `gcc` oracles byte-for-byte; `manifest_crc=3C6CE326`; `fsck.fat 4.2` clean `70 files, 433/3828 clusters`, `13.26 MiB` free; `0` leaks).
- **Desktop external PE32+ launcher:** Added `ShellRegisterExternalLauncher` / `ShellLaunchExternalApp` (`public/include/apex_win32k.h`, `shell/desktop.c`, `base/ntos/init/main64.c`), expanded the Start menu from `6` to `8` items (`Doc Studio (PE64)`, `Probe Missing App`, `Exit to Serial`) with zero changes to closed-desktop `800x600` baseline pixels, updated OOBE welcome (`base/setup/oobe_gui.c`) and Winlogon/desktop to drain queued PS/2 input cleanly, saved/restored active kernel `HWND` across external launches, and added full pre/post resource & GDI leak snapshots (`STATUS_NOT_SUPPORTED` on i386).
- **External application (`\APEX\EXTM28.EXE` -- APEX DOC STUDIO):** Pure Ring 3 MinGW-w64 PE32+ Windows binary (`apps/ext_compat/ext_m28.c`, `43` imports, **zero new DLL exports** -- `331` unique unchanged; `GDI32.DLL` strictly `2` PE sections `.text` + `.edata`; zero `KeUserModeCallback`; `13` audited PE32+ images). Uses `9` pure Ring 3 child controls + `2` top-down 32-bpp DIB previews to chain unmodified upstream `MD2HTML.EXE` (`v0.6.0`), `MINIGZIP.EXE` (`v1.3.2`), and `XXD.EXE` (`v9.1.1616`) over blocking stdio pipes (`> 2,048 B`), persists `5` strict-8.3 files in `C:\M28\*` (`DOC.HTM`, `DOC.GZ`, `HDR.HEX`, `NOTE.TXT`, `STATE.TXT`), verifies in-app (`\M28\MISSING.MD`) and desktop shell (`\APEX\NOAPP.EXE`) negative recovery, and reloads/CRC-verifies `C:\M28\*` after a cold reboot (**Boot 2**).
- **Independent dual-boot QMP & oracle verification:** Added `tools/run_m28_qmp.py` (`12` PPM P6 screendumps, full-frame `800x600` cursor-aware desktop teardown, rootless `fsck.fat -n`, `mcopy`, native host `gcc` byte-for-byte reference oracles, `10/10` `--self-test`), extended `tools/verify_qemu_log.sh` with `--m28` and `--m28-self-test` (`10/10` mutations; **`139/139`** total negative self-tests: `130/130` automatic on `main` + `9/9` i386 manual dispatch), and added `docs/DESKTOP_EXTERNAL_APP_M28_POLICY.md`.
- **i386 CI smoke reassessment checkpoint (Option 2 -- build-only smoke on `main`):** Kept `make ARCH=i386` (`5s`) and `-m32` host tests (`host_ldrtest`/`host_ldrfuzz` `20,000` ops + `host_pe32test`) required on every push/PR; gated the `56s` `qemu-system-i386` 3-boot runtime step behind manual `workflow_dispatch` (`verify_i386_freeze_tag == true`) after `5` consecutive green milestones (M23-M27) caught `0` shared-code defects. Disclosed in `README.md`, `docs/STATUS.md`, and `docs/CI_POLICY.md` that current `main` is no longer automatically booted on `qemu-system-i386` and `i386-freeze-v0.2.38c` (`42b154e`, Run #69) is the last verified boot baseline for i386. Zero i386 source files deleted.

## [0.3.4-m27] - 2026-12-05
### Milestone 27 — Broader Unmodified Third-Party C Utility Compatibility
- **M26 Run #79 Closure & Repo Description:** Closed Milestone 26 (`v0.3.3-m26`, commit `37fbf62`, CI Run #79 — `23` passed, `1` skipped optional manual-dispatch freeze-tag check, `0` failed, `3m 50s` workflow / `3m 47s` job, Step 18 M26 QMP `6s`, `7` PPM screendumps, `479,736` exact desktop px teardown `cursor_delta=44`, `0` leaked windows/brushes/DCs/bitmaps/regions/pages, `5` artifacts) across `README.md`, `docs/STATUS.md`, `docs/ROADMAP.md`, and `docs/CI_POLICY.md`. Refreshed the repository description in `README.md` and GitHub About metadata.
- **Pinned Unmodified Upstream Utilities (`tools/fetch_m27_utils.sh`, zero source patches):** Added SHA-256 & byte-size verified downloaders for `madler/zlib` `v1.3.2` (`zlib-1.3.2.tar.gz`, `1,502,830 B`, zlib License, fixes CVE-2026-27171 -> `\APEX\MINIGZIP.EXE`) and `mity/md4c` `v0.6.0` (`v0.6.0.tar.gz`, `268,862 B`, MIT License, CommonMark 0.31.2 + GFM -> `\APEX\MD2HTML.EXE`), bringing Paragon OS to `3` unmodified upstream C utilities alongside `vim/vim` `v9.1.1616` (`XXD.EXE`). Documented in `docs/THIRD_PARTY_UTILITIES_M27_POLICY.md` and `THIRD_PARTY_LICENSES.md`.
- **Minimal Runtime Additions (`hal64_bridge.c`, `msvcrt_pe64.c`):** Bumped `POOL64_SIZE` `512 KiB -> 1 MiB` (kernel image ends at `~4.71 MiB`, well below `8 MiB` allocator floor), bumped `CRT_HEAP_ARENA_SZ` `256 KiB -> 2 MiB` (for `zlib` deflate windows), added explicit `CRT_STATUS_END_OF_FILE` handling on disk `_read()`, and appended **`+7` exercised `MSVCRT.DLL` exports** (`152 -> 159`; **`331` unique PE32+ exports total**): `bsearch` & non-recursive heapsort `qsort` (`ms_abi` comparators), `clock` (LLP64 `int32_t` ms at `200 Hz`), `_unlink`, `unlink`, `wcstombs` (UTF-16->UTF-8 with surrogate validation & `EILSEQ=42`), and `_wopen` (`ENAMETOOLONG=38`).
- **External Suite & Build Wiring (`ext_m27.c`, `main64.c`, `Makefile`):** Added deterministic fixtures (`m27_doc.md` `3,225 B`, `m27_data.bin` `4,096 B` covering all `256` byte values, `m27_bad.gz` `32 B`), `\APEX\EXTM27.EXE` (`-nostdlib`, `17` `KERNEL32.DLL` imports only, concurrent stdin/stderr worker threads), Boot 1 + Boot 2 `--verify-persist` orchestration (`11` FAT32 artifacts + `C:\M27\MANIFEST.TXT`, `4` negative error-exit + `stderr` tests, `0` leaks), and static `check_pe64_imports.py` coverage for `EXTM27.EXE`, `MINIGZIP.EXE`, and `MD2HTML.EXE`.
- **Independent Host Oracles & Self-Tests (`verify_m27_oracles.py`, `verify_qemu_log.sh`):** Added native host `gcc` oracle verifier compiling the exact unmodified upstream `zlib`, `md4c`, and `xxd` sources to verify `11/11` `mcopy`-extracted FAT32 outputs byte-for-byte (`-DOS_CODE=10`), single-byte RFC 1952 offset `9` diff vs default Linux `OS_CODE=3` (`0x0A` vs `0x03`), Python `gzip.decompress()` interoperability, unlinked `DATA.GZ` absence, and `4/4` host negative parity, plus `6/6` oracle + `10/10` log negative mutation self-tests (**`119/119`** total).

## [0.3.3-m26] - 2026-12-05
### Milestone 26 — Bitmap-Backed GUI Rendering & Reusable Controls
- **M25 Run #75 Closure & CI Housekeeping:** Closed Milestone 25 (`v0.3.2-m25`, commit `2c5e846`, CI Run #75 — `21` passed, `1` skipped optional freeze-tag check, `0` failed, `2m 58s`, `fsck.fat 4.2` clean `48 files, 312/3828 clusters`, `mcopy` oracle `XXD.HEX` `204 B` & `CRT.TXT` `34 B`, `0` leaks) across `README.md`, `docs/STATUS.md`, `docs/ROADMAP.md`, and `docs/CI_POLICY.md`. Prepended `qemu_serial.log` first in the M24 & M25 CI log candidate loops and restored the missing leading `**` on the M23 entry in `Publish coverage summary`.
- **PS/2 Extended Scancodes & Clipped Rasterizers (`ps2_input.c`, `font.c`, `win32k.c`):** Added `0xE0` prefix handling (`VK_UP`, `VK_DOWN`, `VK_LEFT`, `VK_RIGHT`, `VK_HOME`, `VK_END`, `VK_PRIOR`, `VK_NEXT`, `VK_DELETE`, numpad Enter), `EngGetFontLineHeight`, `EngDrawTextToBufferClipped` (top-down & bottom-up + exact clip rect), `Win32kDrawTextRectClipped`, and `Win32kBlitBufferClipped` (`SRCCOPY`/`NOTSRCCOPY`/`SRCINVERT`, opaque `0xFF000000` alpha, higher-`ZOrder` occlusion clipping).
- **Shadow SSDT64 Bitmap & Clipping Pools (`apex_arch64.h`, `arch64.c`):** Added ordinals `0x1017..0x101B` (`CREATE_MEM_DC`, `CREATE_BITMAP`, `BITBLT`, `CLIP_OP`, `TEXT_EXTENT`), `32` DCs (strict window/memory DC destructor separation), `16` 32-bpp `BI_RGB` top-down/bottom-up DIB & compatible bitmaps (`4 MiB` max / `8 MiB` per process in user VA `NX`, CR3-safe metadata-only exit cleanup + immediate `Mm64FreeUserRegion` in `DeleteObject`, dual-DC selection exclusivity, selected-bitmap delete rejection, `-INT32_MIN` guard), `16` rectangular `HRGN`s (copy semantics), 64-bit negative-origin clamping, 4-direction overlapping self-blit, and `Win32k64QueryLastProcessGdiLeaks`.
- **DLL Compatibility Surface (`324` unique exports; zero `KeUserModeCallback`):** Upgraded `GDI32.DLL` (`+10` stateless exports -> `22`, strictly 2 PE sections `.text` + `.edata`: `CreateCompatibleDC`, `DeleteDC`, `CreateCompatibleBitmap`, `CreateDIBSection`, `BitBlt`, `CreateRectRgn`, `SelectClipRgn`, `IntersectClipRect`, `GetClipBox`, `GetTextExtentPoint32W`) and `USER32.DLL` (`+11` exports -> `42`: `SetWindowTextW`, `GetWindowTextW`, `GetWindowTextLengthW`, `EnableWindow`, `IsWindowEnabled`, `GetDlgItem`, `GetDlgCtrlID`, `GetParent`, `IsWindow`, `SetCapture`, `ReleaseCapture`; pure Ring 3 `WS_CHILD` tree with `48` slots = `16` top + `32` child and built-in `BUTTON`, `EDIT`, `LISTBOX`, `STATIC` controls painted clipped inside `EndPaint`).
- **Verification & External Targets:** Added `docs/GUI_BITMAP_CONTROLS_POLICY.md`, external MinGW-w64 app `apps/ext_compat/ext_m26.c` (`\APEX\EXTM26.EXE`), `main64.c` `extm26` command (`0` leaks across windows/brushes/DCs/bitmaps/regions/pages), expanded `check_pe64_imports.py` audit to `EXTM20`/`EXTM21`/`EXTM23`/`EXTM26`, `tools/run_m26_qmp.py` (`7` PPM P6 screendumps incl. `WndOverlay` occlusion repaint and cursor-aware teardown, `8/8` negative PPM self-tests), and `tools/verify_qemu_log.sh --m26` / `--m26-self-test` (`8/8` negative log mutations; **`103/103`** total).

## [0.3.2-m25] - 2026-12-05
### Milestone 25 — Practical Filesystem Namespace & File Operations
- **M24 Run #72 Closure & CI Housekeeping:** Closed Milestone 24 (`v0.3.1-m24`, commit `dd49763`, CI Run #72 — `20` passed, `1` skipped optional freeze-tag check, `0` failed, `3m 15s`) across `README.md`, `docs/STATUS.md`, `docs/ROADMAP.md`, and `docs/CI_POLICY.md`. Tightened the M24 CI verification step to prefer the primary AMD64 Boot 1 serial log over `build/qemu_serial_m18_persist.log`.
- **Full-Volume Strict-8.3 FAT32 Namespace (`public/include/apex_io.h`, `drivers/fs/fat32.c`):** Added nested subdirectories (`FAT32_MAX_PATH_DEPTH = 8`), multi-cluster directory expansion (`fat32_extend_dir`), `FAT1` rollback on `FAT2` write error, FSInfo sectors `1` & `7` sync, full-volume `Fat32WriteWholeFile` (`256 KiB` cap), directory read rejection (`STATUS_FILE_IS_A_DIRECTORY = 0xC00000BA`), `Fat32GetAttributes`, `Fat32CreateDirectory` (exact `.` and `..`, root parent `= 0`), `Fat32RemoveDirectory`, `Fat32DeleteFile`, `Fat32MovePath` (same-dir rename, `FAT32_MOVE_REPLACE_EXISTING`, cross-dir file & subdir move updating `..`, cycle rejection, fault rollback), `Fat32EnumDirectory`, and iterative `Fat32MatchWildcard`.
- **AMD64 VFS, Per-Process CWD & Find Handles (`apex_arch64.h`, `arch64.c`):** Added `SYSCALL64_SEEK_FILE..SYSCALL64_FIND_CLOSE` (`0x23..0x27`), `APEX64_PROC_INFO_ACTIVE_FINDS` (`13`), `8` bounded find handles (`0x7200..0x7207`, up to `128` entries), `AppendOnly` file handles, per-process `Cwd[128]` (default `\APEX`) with `CreateProcessA` `CurrentDirPtr` inheritance, canonical path normalization, and `ps64_path_is_busy` sharing-violation protection.
- **DLL Compatibility Surface (`303` unique exports):** Added `+14` stateless `KERNEL32.DLL` exports (`94 -> 108`: `SetEndOfFile`, `FlushFileBuffers`, `GetFileAttributesA`, `CreateDirectoryA`, `RemoveDirectoryA`, `DeleteFileA`, `MoveFileA`, `MoveFileExA`, `FindFirstFileA`, `FindNextFileA`, `FindClose`, `GetCurrentDirectoryA`, `SetCurrentDirectoryA`, `GetFullPathNameA`; zero new writable globals; upgraded `GetFileSize`/`Ex`, `SetFilePointer`/`Ex`). Added `+14` `MSVCRT.DLL` namespace & 64-bit positioning exports (`138 -> 152`: `remove`, `rename`, `_mkdir`, `_rmdir`, `_chdir`, `_getcwd`, `_filelengthi64`, `_filelength`, `_lseeki64`, `_get_osfhandle`, `fgetpos`, `fsetpos`, `_lock_file`, `_unlock_file`), `512 B` buffered disk writes flushed on `fflush`/`fclose`/`_cexit`, `fopen` modes (`r/r+/w/w+/a/a+`), Win64 LLP64 `int32_t` `fseek`/`ftell`/`_lseek` plus `_fseeki64`/`_ftelli64`, and a 16-slot POSIX fd table (`fd 3..18`).
- **Verification & External Targets:** Added `docs/FILESYSTEM_NAMESPACE_POLICY.md`, external MinGW-w64 harness `apps/ext_compat/ext_m25.c` (`\APEX\EXTM25.EXE`) and CRT-linked child `apps/ext_compat/ext_m25c.c` (`\APEX\EXTM25C.EXE`, producing exact `34 B` `C:\WORK\SUB2\CRT.TXT`), plus unmodified upstream `XXD.EXE` launched in `C:\WORK\SUB2` writing exact `204 B` `XXD.HEX` matching `apps/ext_compat/m16_expected.txt`, Boot 2 fresh-boot persistence (`--verify-persist`), host `mcopy` oracle checks, `0` leaked files/finds/pipes/procs/sync/pages, and `tools/verify_qemu_log.sh --m25` / `--m25-self-test` (`10/10` negative log mutations; **`87/87`** total).

## [0.3.1-m24] - 2026-12-05
### Milestone 24 — Blocking Synchronization & Complete Console Redirection
- **M23 Run #71 Closure & Housekeeping:** Closed Milestone 23 (`v0.3.0-m23`, commit `f64f32d`, CI Run #71 — `19` passed, `1` skipped optional freeze-tag check, `0` failed, `3m 13s`) across `README.md`, `docs/STATUS.md`, `docs/ROADMAP.md`, and `docs/CI_POLICY.md`. Fixed `tools/run_m23_qmp.py` message (`all 6 screendumps` -> `all 7 screendumps`) and reconciled `.spec` stub count (`116` total, `ntdll.dll`: `18`).
- **Kernel Blocking Scheduler & Sync Primitives:** Added full 176-byte `KTRAP_FRAME64` capture in `KiSystemCall64Entry` (`base/ntos/ke/amd64/arch64_asm.S`), blocking thread states (`THR64_BLOCKED_SYNC`, `THR64_BLOCKED_SLEEP`, `THR64_BLOCKED_PIPE_RD`, `THR64_BLOCKED_PIPE_WR`), atomic `sti; hlt; cli` idle halt, FIFO wakeup ordering, `Rip -= 2` (`0F 05`) pipe syscall restart, single-thread/unresolvable deadlock rejection (`STATUS_POSSIBLE_DEADLOCK = 0xC0000194` -> `ERROR_POSSIBLE_DEADLOCK = 1131`), bounded `32`-slot sync objects (`0x7000..0x701F`: Event, recursive/abandoned Mutex, Semaphore), `SYSCALL64_SYNC_CREATE`/`SYNC_OP`/`WAIT_OBJECTS`/`SLEEP` (`0x001F..0x0022`), atomic `bWaitAll` (`1..8` handles, duplicate rejection), `WAIT_ABANDONED_0` (`0x80`), and `StdInPipe` in `base/ntos/ke/amd64/arch64.c` and `public/include/arch/amd64/apex_arch64.h`.
- **DLL Compatibility Surface (`275` unique exports):** Added `+8` stateless `KERNEL32.DLL` exports (`86 -> 94`: `WaitForMultipleObjects`, `CreateEventA`, `SetEvent`, `ResetEvent`, `CreateMutexA`, `ReleaseMutex`, `CreateSemaphoreA`, `ReleaseSemaphore`; zero new writable globals; non-empty names return `ERROR_NOT_SUPPORTED = 50`). Updated `MSVCRT.DLL` (`138` exports) for split `stderr` routing (`a3 = 1`) and buffered `stdin` pipe reading (`&_iob[0]`, `fgetc`/`ungetc`/`fread`/`_read(0, ...)`, clean EOF with `ferror == 0`).
- **Verification & External Targets:** Added `docs/SYNC_AND_CONSOLE_REDIR_POLICY.md`, external MinGW-w64 harness `apps/ext_compat/ext_m24.c` (`\APEX\EXTM24.EXE`) and CRT-linked child utility `apps/ext_compat/ext_m24c.c` (`\APEX\EXTM24C.EXE`) exercising sync primitives, `idle_hlt >= 1`, deadlock rejection, negative redirection/inheritance checks, `2x` `6,144 B` simultaneous `stdin`/`stdout`/`stderr` streaming (`blk_wr >= 1`, strict stream isolation), broken-pipe / early-reader (`--flood`) / early-child (`--early-exit`) recovery, and unmodified upstream `XXD.EXE` invoked with no filename argument fed strictly via redirected `stdin` pipe (`48 B` -> `204 B` exact oracle), with `0` leaked sync objects/pipes/files/procs/pages. Added `tools/verify_qemu_log.sh --m24` and `--m24-self-test` (`8/8` negative log mutations; **`77/77`** total).

## [0.3.0-m23] - 2026-12-05
### Milestone 23 — Interactive External GUI Input, Window Routing & Paragon OS Rename
- **Rename Back to Paragon OS:** Reverted temporary project branding back to `Paragon OS` across kernel banners (`Paragon OS v0.3.0`), subsystems, tools, docs, `CHANGELOG.md`, and `.github/workflows/ci.yml`. Atomically updated paired fixture oracles preserving exact byte lengths (`m13_fixture.txt` `64 B`, CRC32 `0xF1DB3B08`; `m16_fixture.txt` `48 B` -> `m16_expected.txt` `204 B`, SHA-256 `d3cf6bee42512efda3d7e531445ed99ef507c3191fbd0dae6ed9477178d81a47`). Immutable historical tag `i386-freeze-v0.2.38c` (`42b154e`) retains its verbatim `Auberon-OS v0.2.33` boot banner.
- **Doc Reconciliation & New Roadmap (`v0.3.0` - `v0.4.0`):** Updated `README.md`, `docs/STATUS.md`, `docs/ROADMAP.md`, `docs/CI_POLICY.md`, and policy docs to record Milestone 22 (`v0.2.39-m22`, commit `f1b8414`, CI Run #70 public status & artifact pass; sign-in-protected logs not inspected) and adopt the Interactive Application Platform roadmap (**M23 `v0.3.0`** through **M29 `v0.4.0`**).
- **Milestone 23 Multi-Window PS/2 Input & Routing:** Added bounded `64`-entry coalescing PS/2 mouse ring buffer in `drivers/input/ps2_input.c` (strict `(st & 0x21) == 0x21` AUX check, overflow drop, byte-0 sign extension), occlusion-clipped GDI painting in `windows/core/win32k.c` (`Win32kFillRectClipped`, `Win32kDrawTextClipped`), deterministic kernel z-order/focus/hit-test routing in `base/ntos/ke/amd64/arch64.c` (`SYSCALL64_USER_FOCUS_OP = 0x1016`, stale-HWND purge & rejection with `ERROR_INVALID_WINDOW_HANDLE=1400`, clickable `[X]` `WM_CLOSE`), and 4 pure Ring 3 `USER32.DLL` exports (`GetFocus`, `SetFocus`, `GetActiveWindow`, `WindowFromPoint` -> `31` `USER32.DLL` exports, `267` unique DLL exports total, zero `KeUserModeCallback`).
- **Verification Harness:** Added `docs/GUI_INPUT_ROUTING_POLICY.md`, external MinGW-w64 PE32+ app `apps/ext_compat/ext_m23.c` (`\APEX\EXTM23.EXE`, `WndA` + `WndB`, 9-step serial-synced matrix), `tools/run_m23_qmp.py` (chunked `<= 60 px` relative QMP `input-send-event`, `send-key`, 7 PPM P6 screendumps, cursor-aware teardown check, `8/8` negative PPM self-tests), and `tools/verify_qemu_log.sh --m23` / `--m23-self-test` (`7/7` negative log mutations; **`69/69`** total negative self-tests).

## [0.2.39-m22] - 2026-12-05
### Milestone 22 — Freeze i386 & Transition to AMD64-First Development
- **Frozen i386 Baseline:** Preserved verified `v0.2.38c` commit `42b154e` (CI Run #69, 17/17 steps PASS in `2m 57s`) with annotated tag `i386-freeze-v0.2.38c`, preservation branch `i386-frozen`, `docs/I386_FREEZE_BASELINE.md`, and clean-checkout verifier `tools/verify_i386_freeze.sh`. Zero i386 source files deleted.
- **AMD64-First Defaults & Policies:** Switched `Makefile` default to `ARCH ?= amd64`, pinned explicit `ARCH=i386` in `tools/build_and_boot.sh` and `tools/build_and_boot_gui.sh`, added `docs/CI_POLICY.md` and `docs/I386_SHARED_CODE_AUDIT.md`, and reconciled `README.md`, `docs/STATUS.md`, `docs/ROADMAP.md`, and CI Step 15 coverage summary.
- **Hardened M21 Integration Workflow:** Updated `apps/ext_compat/ext_m21.c` with forced live worker/child overlap (`overlap>=4` while `XXD.EXE \APEX\M21IN.BIN` is blocked on the `2,048 B` pipe) and explicit per-run `APEX64_PROC_INFO_PIPE_BUFSZ`/`BlockWriteCount > 0` assertions; upgraded `tools/run_m21_qmp.py` with pre-launch `m21_frame0_desktop.ppm` capture, bit-exact `480,000 px` teardown verification (`BOX_WINDOW_OUTER` `257,125 px` + `BOX_TASKBAR_TABS` `16,560 px`), and `8/8` negative PPM self-tests; expanded `tools/verify_qemu_log.sh --m21-self-test` to `8/8` (`overlap=0`, `blk_wr=0`, PFN backreference); configured `3x` repeated fresh-disk M21 runs and optional `workflow_dispatch` freeze-tag verification in `.github/workflows/ci.yml`.

## [0.2.38-m21] - 2026-12-05
- Milestone 21: Integrated application workflow (completes M18-M21 roadmap).
- Added read-only resource-count telemetry queries (APEX64_PROC_INFO_OPEN_FILES, APEX64_PROC_INFO_ACTIVE_PIPES, APEX64_PROC_INFO_ACTIVE_PROCS) and Ps64QueryResourceCounts() for exact 0-leak assertions across repeated workflow cycles.
- Added external MinGW-w64 GUI orchestrator apps/ext_compat/ext_m21.c (EXTM21.EXE, -Wl,--subsystem,windows, 45 imports) spawning unmodified XXD.EXE in dual-CR3 child processes with redirected stdout (204 B M21OUT.TXT + 4,352 B M21BIG.TXT > 2,048 B pipe & > 4,096 B cluster), overlapping with a CRITICAL_SECTION/Process Heap worker thread, 3x repeat zero-leak verification, missing-child (ERR2) & injected FAT32 write-fault (ERR29) recovery checks, pure Ring 3 GUI summary displaying live captured XXD.EXE hex bytes, and --verify-persist mode.
- Added extm21 and extm21-verify kernel shell commands, pure-Python QMP & persistence harness tools/run_m21_qmp.py (6/6 negative PPM self-test), verify_qemu_log.sh --m21/--m21-self-test (6/6), rootless CI fsck.fat/mcopy SHA-256 oracle, docs/INTEGRATED_WORKFLOW_POLICY.md, and reconciled Milestone 20 Run #66 closure in docs/STATUS.md.

## [0.2.37-m20] - 2026-12-05
- Milestone 20: First external Ring 3 GUI application (amd64).
- Hardened i8042 PS/2 keyboard IRQ1 FIFO (32-entry queue with aux port separation) and added Win32k client rect, active window count, and queue reset helpers.
- Implemented Shadow SSDT syscalls 0x1006..0x1015 with ProbeForRead/ProbeForWrite under kernel SEH, bounded window/GDI brush/DC tables, client-rect clipping, low-priority WM_PAINT synthesis, atomic cli/sti;hlt wait, and per-process leak snapshotting & teardown.
- Added real PE32+ Ring 3 USER32.DLL (0x188000000, 27 exports, pure Ring 3 message pump with zero KeUserModeCallback) and GDI32.DLL (0x18A000000, 12 exports, COLORREF/XRGB8888).
- Added separately compiled MinGW-w64 GUI app apps/ext_compat/ext_m20.c (EXTM20.EXE, -Wl,--subsystem,windows), extm20 kernel shell command with 0-leak assertions, pure-Python serial-synced QMP harness tools/run_m20_qmp.py (PPM P6 exact RGB & delta checks, 6/6 negative self-test), verify_qemu_log.sh --m20/--m20-self-test (5/5 mutations), docs/GUI_AND_QMP_POLICY.md, and reconciled Milestone 19 Run #65 closure in docs/STATUS.md.

## [0.2.36-m19] - 2026-12-05
- Milestone 19 (amd64): dual-CR3 Ring 3 child process isolation (`PS64_USER_PROCESS[4]`, `MAX_USER_THREADS64=8`, deferred safe `Mm64DestroyAddressSpace` and PFN frame reclamation with 0 leaked pages).
- Kernel anonymous pipes (`APEX64_PIPE[8]`, 2,048-byte ring buffer guarded by `g_PipeLock64`, blocking read/write via `STATUS_PENDING` backoff under IRQ0 preemption, and `STATUS_PIPE_BROKEN` EOF on writer close).
- Added syscalls `0x001A`..`0x001E` (`CREATE_PIPE`, `CREATE_PROCESS`, `WAIT_PROCESS`, `QUERY_PROC_INFO`, `SET_HANDLE_INFO`) and `KERNEL32.DLL` exports `CreatePipe`, `SetHandleInformation`, `CreateProcessA`, `GetExitCodeProcess` (86 KERNEL32 / 138 MSVCRT exports).
- Updated `MSVCRT.DLL` `crt_write_stdout` to pass `&written` and retry on `STATUS_PENDING`.
- Added external PE32+ verification binaries `EXTM19.EXE` and `EXTM19C.EXE` (dual-CR3 isolation, echo, 12,288 B > 2,048 B streaming pipe preemption, exit code 42, 3x repeat leak check, missing executable `ERROR_FILE_NOT_FOUND`).
- Extended `tools/verify_qemu_log.sh` to 18/18 amd64 negative log mutations (preserving 4/4 i386 and 5/5 fallback mutations).
- Added `docs/PROCESS_AND_PIPE_POLICY.md` and reconciled Milestone 18 CI closure (`v0.2.35h`, Run #64) in `docs/STATUS.md`.

## [v0.2.33] - Milestone 17: Concurrency Correctness & CI Evidence
- Implemented real recursive CRITICAL_SECTION, serialized GetProcessHeap/VirtualAlloc/HeapAlloc/HeapReAlloc/HeapFree/HeapDestroy in KERNEL32.DLL, and exposed CreateThread/WaitForSingleObject/ExitThread/GetCurrentThreadId.
- Hardened dynamic loader state machine (FREE -> LOADING -> LOADED -> UNLOADING -> FREE) with cross-thread STATUS_PENDING wait, per-transaction DllMain failure rollback, and UNLOADING lookup/double-free rejection.
- Added coordinated 2-thread Ring 3 test EXTM17.EXE (+ EXTM17A.DLL, EXTM17F.DLL) verifying preemptive heap, same-DLL load, interleaved failure rollback, and unload-vs-lookup.
- Hardened Milestone 16 output delimiter framing (16/16 amd64 + 5/5 i386-fallback negative self-tests) and retained all 4 guest logs as CI artifacts on success and failure.

## [v0.2.32] - Hardening & Verification Closure (Milestones 12-16)
- Tightened Milestone 16 output oracle to byte-for-byte comparison against `apps/ext_compat/m16_expected.txt` delimited by `[EXTM16_64] END_OUTPUT`, with 12/12 negative log-mutation self-tests (including extra and reordered `xxd` output).
- Added CI verification for `i386` CPU feature-gating fallback paths (`-cpu pentium3` PAE-without-NX and `-cpu pentium` no-PAE clean halt).
- Reconciled `docs/STATUS.md`, `docs/DYNAMIC_MEMORY_AND_LOADER_POLICY.md`, and CI summary wording with current implementation.

## [v0.2.31c] - Milestone 16: Unmodified Third-Party Console Utility (`xxd`)
- Pinned unmodified upstream `vim/src/xxd/xxd.c` (`v9.1.1616`, SHA-256 verified), expanded `MSVCRT.DLL` (138 exports, 48-byte `_iobuf` + buffered `FILE *` stdio) and `KERNEL32.DLL` (78 exports), verified `XXD.EXE \APEX\M16FIX.TXT` in Ring 3 with 0 leaked pages.

## [v0.2.30] - Milestone 15: i386 PAE Paging & Hardware NX
- Switched `i386` bootstrap and VMM to 3-level 64-bit PAE paging (`CR4.PAE=1`) with CPUID-gated `IA32_EFER.NXE=1`, Ring 3 fault containment, and live `qemu-system-i386` RX exec / NX `#PF Err=0x15` / RO write `#PF Err=0x07` verification.

## [v0.2.29c] - Milestone 14: Uniprocessor AMD64 Timer-Driven Preemption
- Added PIT IRQ0 (`200 Hz`) Ring 3 preemption preserving GPRs, 512-byte `FXSAVE`/`FXRSTOR` SSE2/x87, and per-thread `TEB64` `IA32_GS_BASE`, plus IRQL interrupt-save spinlocks (`[PREEMPT64]`).

## [v0.2.28b] - Milestone 13: File Input & CRT-Linked Target (`EXTCKSUM.EXE`)
- Implemented read-only FAT32 `CreateFileA`/`ReadFile`/`WriteFile`/`CloseHandle`/`GetCommandLineA` and clean-room `MSVCRT.DLL`, verified via `EXTCKSUM.EXE \APEX\M13FIX.TXT` (`CRC32=0x6F794936`).

## [v0.2.27] - Milestone 12: Dynamic Memory & Runtime DLL Loading
- Implemented `VirtualAlloc`/`VirtualFree`/`VirtualProtect`, Process Heap, and `LoadLibraryA`/`GetProcAddress`/`FreeLibrary` with Ring 3 `DllMain` outside kernel locks and atomic rollback (`[EXTM12_64]`).

## [0.2.22] - 2026-11-30
### Fixed & Added
- Made `Mm64ProtectUserRegion` (`base/ntos/mm/amd64/vmm64.c`) atomic via a two-pass preflight + apply design with interrupts masked across both passes, ensuring failed protection calls leave all existing PTEs completely unchanged; added `Mm64QueryPteFlags`.
- Added `run_protect_atomicity_tests64()` (`[PROT64]`) in `base/ntos/init/main64.c` testing mapped–hole–mapped non-mutation in both kernel PTEs and live Ring 3 write behavior (`prot_atomic64.exe`), multi-page 3-page `RW+NX -> RX` execution (`0x2468`), and invalid range boundaries, enforced in `tools/verify_qemu_log.sh`.


## [0.2.21] - 2026-11-30
### Fixed
- Isolated `i386` Ring 0 trap and `SYSENTER` stacks (`g_Ring0TrapStack32` in `base/ntos/ke/gdt.c` for `g_BspTss.Esp0`, and `g_Ring0SysenterStack32` in `base/ntos/ps/ps.c` for `IA32_SYSENTER_ESP`) from the live bootstrap kernel stack, fixing the post-`NtTerminateProcess` `#PF` bugcheck (`CR2=0xF000FF58`) caught by `qemu-system-i386` CI.


## [0.2.20] - 2026-11-30
### Added & Fixed
- Established and documented the `i386` non-PAE memory-protection policy (`docs/I386_MEMORY_PROTECTION_POLICY.md`): added `MmProtectVirtualMemory` and `MmQueryPteFlags` in `base/ntos/mm/vmm.c`, rejected RWX sections and pairwise page-rounded section overlaps in `base/ntos/mm/pe.c`, loaded PE32 images in `PAGE_READWRITE` before applying per-section `PAGE_READONLY`/`PAGE_EXECUTE_READ`/`PAGE_READWRITE` protections, and switched `tools/mkpe32.py` `.text` from RWX (`0xE0000020`) to RX (`0x60000020`).
- Extended `tools/host_pe32test.c` with `mprotect`-backed effective permission checks (`SIGSEGV` on header/`.text` writes, RW `.data`, RWX and overlap rejection).
- Added in-kernel `[MM32]` PTE verification in `base/ntos/init/main.c` and a dedicated `qemu-system-i386` boot & protection-policy verification step in `.github/workflows/ci.yml`.


## [0.2.19] - 2026-11-30
### Security
- Hardened the raw i386 PE32 loader (`base/ntos/mm/pe.c`): validated complete section-header tables against `raw_size`, replaced overflow-prone range additions with subtraction/division bounds checks (`pe32_range_ok`, `pe32_table_ok`), validated entry-point and all `DataDirectory` ranges pre-allocation, and rejected malformed/oversized/odd/unsupported relocation blocks and out-of-image patch targets instead of silently stopping.
### Added
- Added `tools/host_pe32test.c` exercising `base/ntos/mm/pe.c` directly (valid PE32 load & `HIGHLOW` relocation + truncated/overflow/entry-point/malformed-reloc/OOB negative cases), compiled and run on both 64-bit and real 32-bit (`gcc -m32`) builds in `.github/workflows/ci.yml`.


## [0.2.18] - 2026-11-30
### Fixed
- Aligned the 3 `[TJF]` PASS marker strings in `tools/verify_qemu_log.sh` to match the exact spacing emitted by `drivers/fs/tjf.c`.
### Added
- Added `tools/host_ldrfuzz.c` covering forced PE32/PE32+ rebasing, on-demand DLL import callback resolution, and a deterministic 5,000-case malformed-PE corpus fuzzer (seed `0xA9E505F00218`), executed on both 64-bit and real 32-bit (`gcc -m32`) builds in `.github/workflows/ci.yml`.


## [0.2.17] - 2026-11-30
### Added
- Added `SYSCALL64_PROTECT_VM` (`0x0009`) and live Ring 3 effective-permission verification fixtures (`wx_trans_exec64.exe`, `wx_trans_ro64.exe`) proving RWX rejection, valid `RW+NX -> RX` transition execution (`0x1337`), and post-RX write `#PF` enforcement (`CR2=0x171000000`).
- Upgraded `base/ntdll/ntdll_native64.c` to dynamically format and assert the actual runtime `>4 GiB` pointer (`actual=0x0000000200000000`) rather than printing a static literal.
- Added `tools/verify_qemu_log.sh` with `--self-test` (6 negative log mutations: missing `[SEC64]`, missing `[WXTRANS64]`, missing `>4 GiB` actual VA, injected `FAIL`, injected `*** STOP:`, and simulated timeout before prompt) wired into `.github/workflows/ci.yml`.


## [0.2.16] - 2026-11-30
### Added
- Added lower-half empty page-table pruning (`prune_empty_user_tables`) and `Mm64FreeUserRegion` in `base/ntos/mm/amd64/vmm64.c` so failed allocations and unmaps reclaim empty user PT/PD/PDPT frames without touching shared kernel upper-half tables.
- Added atomic partial-load rollback in `Pe64LoadImage` and `on_demand_load_dll64` using `LdrSnapshotModuleMask` / `LdrRollbackModules` (`lib/apex_ldr/ldr.c`) to unmap and unregister newly loaded dependency DLLs and image pages on relocation, import, or protection failure.
- Added deterministic `Mm64InjectFault` hooks and a 3x repeated 4-stage partial-failure rollback verification suite (`[ROLLBACK64]`: alloc, map, partial-DLL import, protect + post-failure `WIN32HEL.EXE` launch) enforced in `.github/workflows/ci.yml`.


## [0.2.15] - 2026-11-30
### Security
- Fixed 32-bit multiplication wraparound in `lib/apex_ldr/ldr.c` export table bounds checks by replacing `(SIZE_T)count * elem_size` with overflow-safe `pe_view_table_ok` (division-based 64-bit check) and 64-bit forwarder range arithmetic.
- Required an explicit all-zero terminating `IMAGE_IMPORT_DESCRIPTOR` within `imp_size` in `LdrResolveImportsEx`, rejecting truncated, zero-size nonzero-RVA, and unterminated import chains.
- Removed untrusted in-image `SizeOfImage` header inference from `infer_image_size` (only registered module sizes are trusted; callers must pass explicit buffer lengths via `*Ex` APIs).
### Added
- Extended `tools/host_ldrtest.c` with PE32 + PE32+ valid boundary cases, 32-bit overflowing export counts (`0x40000001`, `0x80000001`), boundary-crossing tables, truncated/unterminated import chains, and unregistered-buffer legacy rejection.
- Added real 32-bit (`gcc -m32`) `host_ldrtest32` build and execution to `.github/workflows/ci.yml`.


## [0.2.14] - 2026-11-30
### Fixed
- Preserved all SysV caller-saved user GPRs (`%rdi`, `%rsi`, `%rdx`, `%r8`, `%r9`, `%r10`) and exact 16-byte stack alignment across `KiDispatchSyscall64` in `KiSystemCall64Entry` (`arch64_asm.S`), fixing the `0x3F8` COM1 register leak into `NATIVE.EXE`'s exit status and restoring suppressed `NATIVE.EXE` TEB64/PEB64 and canonical-probe `PASS` logs.
### Added
- Recorded kernel-side `g_LastUserExitStatus64` (`Ps64GetLastExitStatus`) and added end-to-end Ring 3 zero (`0x00000000`) and distinctive nonzero (`0xC0001337`) exit-status regression fixtures across diagnostic COM1 syscalls in `main64.c`.
- Enforced `NATIVE.EXE` `NTSTATUS=0x0`, `[EXIT64]`, all three `NATIVE.EXE` `[PASS]` markers, and `! grep -Fq FAIL` / `! grep -Fq '*** STOP:'` assertions in `.github/workflows/ci.yml`.


## [0.2.13] - 2026-11-30
### Fixed
- Preserved user `%r10` across `KiDispatchSyscall64` in `KiSystemCall64Entry` (`arch64_asm.S`), fixing the Ring 3 `#GP` in `NATIVE.EXE` after `syscall`.
- Narrowed `WriteConsoleA` syscall status check to signed 32-bit `int32_t` in `kernel32_pe64.c` so zero-extended `NTSTATUS` error codes (e.g. `0xC000000D`) are recognized as failures.
- Assigned a dedicated 16 KiB `g_Ring0TrapStack64` to `g_Tss64.Rsp0` and restored kernel `GSBASE` via `swapgs` before `Ps64TerminateCurrentNative` in `KiTrapHandler64` (`arch64.c`), preventing Ring 3 traps from clobbering the live kernel stack frame or leaving user `GSBASE` active.


## [0.2.12] - 2026-11-30
### Fixed
- Fixed `#UD` crash on baseline `qemu64` CPUs (Ubuntu 24.04 GCC 13 emitted BMI2 `shrx` in `Hal64PrintHex` and kernel code): locked `tools/toolchain-gcc.mk` and `tools/toolchain-clang.mk` to `-march=x86-64 -mno-avx -mno-bmi -mno-bmi2` for amd64 and `-march=i686` for i386.


## [0.2.9] - 2026-11-30
### Fixed
- Fixed QEMU CI boot failure (empty `qemu_serial.log`): added `-boot d` and `index=0` so QEMU boots `apex_os64.iso` instead of attempting to boot the raw FAT32 data disk `apex_disk64.img`, enabled GRUB serial output in `grub.cfg`, and added `-vga std`.


## [0.2.8] - 2026-11-29
### Added & Fixed
- Hardened `lib/apex_ldr/ldr.c` with a validated `PE_IMAGE_VIEW` abstraction (`pe_view_range_ok`, `pe_view_cstr_ok`): bounds-checked data directories against `NumberOfRvaAndSizes` and `SizeOfOptionalHeader`, bounded import descriptor/INT/IAT/ImportByName traversal and writes, bounded export tables and strings, capped forwarder recursion depth (`8`) against cycles, and validated relocation block and patch-target extents.
- Added malformed nested-PE regression tests (OOB relocation target, OOB IAT write, self-forwarding cycle) to `tools/host_ldrtest.c`.
- Enforced uniform W^X across `Mm64MapPageInSpace` and `Mm64ProtectUserRegion`, guarded `ensure_table` against overwriting existing large-page entries, and added alternate-base fallback placement + `LdrApplyRelocationsEx`/`LdrResolveImportsEx` in `Pe64LoadImage`.
- Added exact `RIP` assertion to the NULL fault oracle in `main64.c` and aligned PASS wording with the assertions.


## [0.2.7] - 2026-11-29
### Fixed
- Enforced system-wide W^X across `SYSCALL64_ALLOC_VM` and `Mm64AllocUserRegion` (ordinary allocations map `RW+NX`, and any simultaneous `PAGE64_RW` without `PAGE64_NX` request is rejected).
- Replaced generic access-violation checks in `main64.c` with exact hardware fault oracles via `Ps64GetLastUserFault` (verifying Vector 14, exact `ErrCode` P/W/U/I-D bits, exact `RIP` and `CR2`, plus explicit `0xDEAD` exit sentinels if a forbidden write/exec ever succeeds).
- Fixed `MmAllocateGuarded` to free the newly allocated physical frame when `Mm64MapPage` fails.
- Upgraded `SYSCALL64_WRITE_CONSOLE` to a single-capture copy into a kernel-owned buffer before emitting output.


## [0.2.6] - 2026-11-29
### Added & Fixed
- Enforced strict W^X in `Pe64LoadImage`: images map RW+NX initially, RWX sections are rejected, pairwise page-rounded section/header overlaps are rejected, and `Mm64ProtectUserRegion` errors are propagated; switched `tools/mkpe64.py` to pure RX (`0x60000020`).
- Added 1-GiB physical frame allocation bitmap (`g_PhysUsedBitmap`) to guard against double-frees and invalid frees, closed guarded-page frame leaks in `mm64_unmap_page`, and reclaimed the diagnostic startup CR3 in `KiSystemStartup64`.
- Made `SYSCALL64_WRITE_CONSOLE` atomic by validating/touching the full request buffer before emitting output.
- Added live Ring 3 hardware protection fault tests in `main64.c` (`fault_ro64.exe` writing RX `.text`, `fault_nx64.exe` executing RW+NX stack, and `reject_rwx64.exe` RWX rejection) verified in CI.


## [0.2.5] - 2026-11-29
### Added & Fixed
- Added intrusive physical frame free-list (`Mm64FreePhysPage` / `Mm64GetActivePages`) and full 4-level user page-table walk & frame reclamation in `Mm64DestroyAddressSpace`.
- Added mapping-collision rejection in `Mm64MapPageInSpace`, mid-region rollback in `Mm64AllocUserRegion`, and per-section W^X + NX (`PAGE64_NX`) protection in `Pe64LoadImage` plus NX on user stack, PEB, and TEB.
- Added header-overlap and executable-entry-point validation in `Pe64LoadImage` and switched `KERNEL32.DLL`/`WIN32HEL.EXE` `.text` sections to pure RX (`0x60000020`).
- Added chunked `WriteConsoleA` with accurate partial-write accounting and full DC slot reset in `GdiCreateCompatibleDC`.
- Added real Ring 3 `#PF` fault-containment test (`fault_test64.exe`), zero-leak physical page assertion, and asserted 2x `WIN32HEL.EXE` launch/exit status in `main64.c` and CI (plus clean `RELAY=1` rebuild).


## [0.2.4] - 2026-11-29
### Fixed
- Fixed CR3 / page-table root mismatch: `Mm64MapPage` now targets the active CR3 via `Mm64MapPageInSpace` instead of hardcoded `boot64_pml4`, syncing new upper-half kernel entries.
- Unified `Ps64RunNativePeImage` failure cleanup so every post-switch exit reliably restores CR3, clears `g_InUser64`, and tears down the process address space via `Mm64DestroyAddressSpace`.
- Hardened `Pe64LoadImage` with full header, section-table, section-destination, image-base/range, and entry-point bounds validation, and propagated relocation and import-resolution failures.
- Replaced unbounded `SYSCALL64_DISPLAY_STRING` with bounded `copy_user_cstr64`, added length-bounded `SYSCALL64_WRITE_CONSOLE`, fixed `WriteConsoleA` length/error semantics, and validated full rounded ranges in `SYSCALL64_ALLOC_VM` and `Mm64AllocUserRegion`.
- Completed typed `GdiSelectObject` / `GdiDeleteObject` (DIB, brush, font, stock), font-aware `GdiGetTextMetricsW`, and `U32ShowWindow` visibility/state semantics.
- Fixed literal `grep -Fq` assertions and added `qemu_serial.log` artifact upload + automated negative/repeated-launch boot checks in `.github/workflows/ci.yml`.
- Relabeled `sched64.c` diagnostic output accurately as Cooperative and hardened `tools/stage_qt5_real.sh` with pinned version and presence verification.


## [0.2.0] - 2026-11-29
### Added
- **Phase 14A–14E:** FOSS DejaVu font pack (`FONTS.PAK`), 14 GNOME Adwaita icons (`ICONS.PAK`), 4 procedural wallpapers, 5-tab Control Panel, interactive File Explorer, Notepad, Calculator, Regedit, Paint, Web Browser, Media Player, and Classic Games Suite (Minesweeper, Snake, Tic-Tac-Toe).
- **Phase 15A:** Dual-architecture PE32/PE32+ loader (`lib/apex_ldr`) with `HIGHLOW`/`DIR64` relocations, recursive export forwarders, Windows 10/11 API-Set redirection (`api-ms-win-*`/`ext-ms-win-*`), and DLL provenance load policy.
- **Phase 15B:** Ring 3 SSE/SSE2 enablement (`CR4.OSFXSR | CR4.OSXMMEXCPT`, `MXCSR=0x1F80`) and 512-byte `FXSAVE`/`FXRSTOR` context switching on `i386` and `amd64`; freestanding `kernel32` core with RFC 3629 `CP_UTF8`, UTF-16LE, `GetLastError`/`SetLastError`, noisy `DeviceIoControl` stubs; upgraded `host_specgen` `RELAY=1` argument, return-value, and `LastError` tracing.
- **Phase 15C–15D:** `USER32` W-API message-loop and `GDI32` 32-bpp `CreateDIBSection`/`BitBlt` software backing store (Qt 5.15 `qwindows.dll` surface); `ADVAPI32` Registry W-API -> CM and `WS2_32` WinSock 2.2 -> AFD bridges; Windows 7 SP1 (`6.1`) registry identity; 7 Stage-1 host regression tests.
- **Phase 16 & Repo Hygiene:** Expanded 13-app FOSS Suite Hub, double-buffered `800x600x32` `win32k.sys` compositor + dirty-flag desktop redraw, `amd64` worker yield fix, freestanding Clang memops, tag-pinned out-of-tree `tools/fetch_upstream_sources.sh`, GitHub Actions dual-arch CI, and root MIT `LICENSE`.

## [0.1.0] - 2026-11-28
- Initial dual-architecture (`i386` + `amd64`) NT-inspired kernel, Executive, HAL, FAT32/TJF filesystems, NDIS/RTL8139 + TCP/IP, BGA `800x600x32` desktop, OOBE, and clean-room SEH/specgen/dual-mode test framework (Phases 1–13D).

## [0.2.1] - 2026-11-29
### Security & Hardening
- Hardened `KiDispatchSyscall64` with centralized `copy_user_cstr64` + `ProbeForRead`/`ProbeForWrite` under `APEX_TRY`/`APEX_EXCEPT`.
- Fixed off-by-one NUL terminator write in `SYSCALL64_READ_FILE_TEXT`.
- Contained Ring 3 user-mode exceptions in `KiTrapHandler64` to terminate only the faulting process instead of halting the kernel.
- Activated isolated per-process CR3 address space switching in `Ps64RunNativePeImage`.
### CI, Portability & Documentation
- Added automated `qemu-system-x86_64` Multiboot ISO boot verification to `.github/workflows/ci.yml`.
- Auto-gated x86_64-assembly host tests (`host_sehtest`/`host_apextest`) in `Makefile` for ARM64 host portability.
- Explicitly labeled `tools/mkqt5pack.py` outputs as PE loader test fixtures and added `docs/STATUS.md` maturity matrix.

## [0.2.2] - 2026-11-29
### Removed
- Deleted fake `tools/mkqt5pack.py` placeholder Qt DLL generator (`mov eax, 1; ret` stubs) from the source tree and `Makefile`.
### Added
- Replaced all remaining `gdi32.spec` stubs (`StretchDIBits`, `CreateSolidBrush`, `GetStockObject`, `SetBkMode`, `SetTextColor`, `CreateFontIndirectW`, `GetTextMetricsW`) and 6 `user32.spec` stubs (`TranslateMessage`, `BeginPaint`, `EndPaint`, `ShowWindow`, `UpdateWindow`, `GetSystemMetrics`) with real implementations in `lib/apex_win32/win32_subsys.c`.
- Added `tools/stage_qt5_real.sh` to stage genuine upstream Qt 5.15 LTS DLLs out-of-tree.

## [0.2.3] - 2026-11-29
### Added
- Built deployable Ring 3 PE32+ `KERNEL32.DLL` (`base/subsys/kernel32_pe64.c` + `tools/mkpe64_dll.py`) exporting real MS x64 ABI `GetLastError`, `SetLastError`, `GetTickCount64`, `WriteConsoleA`, and `ExitProcess`.
- Built IAT-importing Ring 3 console PE32+ executable `WIN32HEL.EXE` (`base/subsys/win32hello64.c` + `tools/mkpe64_imp.py`) with zero hardcoded Paragon syscalls.
- Wired on-demand FAT32 PE32+ DLL loading into `Pe64LoadImage` (`vmm64.c`) and per-process `LdrInitialize()` into `Ps64RunNativePeImage` (`arch64.c`).
- Extended GitHub Actions QEMU Boot CI to verify live Ring 3 dynamic `KERNEL32.DLL` loading, IAT binding, `TEB64.LastErrorValue` roundtrip, and `WriteConsoleA` output on every commit.
