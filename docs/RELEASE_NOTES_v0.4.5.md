# Apex OS `v0.4.5` (AMD64 Developer Preview) — Release Notes

> **STATUS: FINALIZED — UNPUBLISHED (`VERSION=0.4.5` on `m44-release-readiness`, finalized `2026-12-14` UTC / `2026-12-13` PST).**
> Phase B (`VERSION=0.4.5`) passed qualification on `2026-12-13` UTC at designated artifact-producing commit **`3f562b184a11a08fe08ff64e948ea20438e1b1ef`** ([RC Run #5](https://github.com/SEASONINREVERSES/apex-os/actions/runs/49166917593) PASS, `20/0/0` API; [CI Run #142](https://github.com/SEASONINREVERSES/apex-os/actions/runs/49166920501) PASS, `53/2/0` API; preceded by `a43c44f` CI Run #141 PASS and failed RC Run #4 at step 12) and was accepted on reported evidence by independent reviewer **GPT-6.2 Sol (`2026-12-13`)** with recommendation **`GO WITH OWNER-APPROVED LIMITATIONS`**. Phase A pre-version evidence (`VERSION=0.4.1`, `6b8a45c`, [CI Run #140](https://github.com/SEASONINREVERSES/apex-os/actions/runs/49162031099), `53/2/0` API; failed predecessor `0f4ca07`, [CI Run #139](https://github.com/SEASONINREVERSES/apex-os/actions/runs/49119449204)) is kept strictly distinct and never substituted for `0.4.5` artifacts. Per explicit owner approval (`2026-12-14T01:05:48Z`), Phase D lands as a **doc-only commit** verified by normal `ci.yml` without rebuilding the RC bundle, retaining **`3f562b184a11a08fe08ff64e948ea20438e1b1ef` / RC Run #5** as the sole designated candidate bundle. **`v0.4.5` has NOT yet been merged to `main`, tagged, or published as a GitHub Release** — Phase E awaits a separate explicit owner decision.

## Release Classification & Target Retargeting

- **Classification:** **AMD64 Developer Preview** (recommended `GO WITH OWNER-APPROVED LIMITATIONS`; final merge, tag, and publication remain gated on separate explicit Phase E owner authorization).
- **Retargeted from `v0.5.0` to `v0.4.5`:** Per M44 Work Order §23, this release is retargeted to **`v0.4.5`** rather than `v0.5.0`. **`v0.5.0` remains deferred** until genuine upstream Qt libraries (via an Apex QPA plugin, `libqapex`) and broader Win32/NT PE64 compatibility layers are operational.
- **Preceding published prereleases:** `v0.4.0` (tag commit `ebf019b`, published `2026-12-06T13:01:38Z`) and `v0.4.1` (tag commit `8853b08`, [CI Run #94](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47659446191), published `2026-12-06T15:05:33Z`).

## What Changed Since `v0.4.1` (M31–M44)

### 1. Real-Payload Graphical Installer & Independent BIOS Boot (`M41`, `M42`, `M44-03`–`M44-06`)
- Replaces synthetic/placeholder installation behavior with required real release kernel (`apex_krnl64.elf`) and runtime payload staging, pre-write validation, chunked post-write read-back verification, and truthful non-rollback failure reporting (`base/setup/install_engine.c`).
- Interactive 6-page GUI installer (`base/setup/gui_installer.c`) over a filtered per-window `UserWm` message queue and DejaVu bitmap text rendering, displaying the official `Ape X` 128×128 RLE logo (`FNV-1a = 0x9C3D7EE6`), `ext2`-only Disk Select with Tab/arrow focus-halo cycling, explicit wipe confirmation gate, and zero-write pre-confirmation cancellation.
- Embeds unmodified upstream **GNU GRUB `2.14`** (`i386-pc` legacy BIOS MBR bootstrap + post-MBR `core.img`, `GPL-3.0-or-later`, fetched and verified via OpenPGP direct primary-key `VALIDSIG BE5C23209ACDDACEB20DB0A28C8189F1988C2166`).
- Verified in headless QEMU `10.2.1` / QMP at **`VERSION=0.4.5`** (`3f562b1`, [CI Run #142](https://github.com/SEASONINREVERSES/apex-os/actions/runs/49166920501), following pre-version Phase A `VERSION=0.4.1` at `6b8a45c`, [CI Run #140](https://github.com/SEASONINREVERSES/apex-os/actions/runs/49162031099)) across:
  - **5 interactive PS/2 installer scenarios (16 PNG screenshots):** pre-write zero-write cancel, full install with `COPY_PAYLOAD` hold (`writes=1278`, `e2fsck=PASS`, `payload_sha256=PASS`), mid-write fault, 89-character `ACTIVATE` fault + unpaused retry, and missing-payload pre-write refusal.
  - **3-VM cold-boot end-to-end independent install** in a two-IDE-disk VM 1 topology (readonly ISO at `ide1-cd0`, `source_media.img` attached writable at `ide0-hd0` because QEMU rejects `readonly=on` on `if=ide,media=disk` and verified unchanged via host before/after SHA-256 `4c328431eafe36c111b699b21d0b5e7b3bf03a298f082730352d526f3b9f1ffa`, disposable 292 MiB target disk at `ide0-hd1`), followed by **ISO-detached Boot 1** to desktop with Apex Doc Studio save + ATA `0xE7` flush and **ISO-detached Boot 2** cold reopen with 5/5 SHA-256 parity, `fsck.fat=0`, `e2fsck=0`, and installed kernel parity (`68a62d4912c02fd4c3491bfe6067d87237988e3b8a403ec20a0237ea1e659d20`).

### 2. Filesystems (`M34`, exFAT Shelved/Removed)
- **Active filesystems:** Writable strict-8.3 **FAT32** (runtime/user partition) and writable **ext2** rev 1 (sole supported bootable root partition; `> 4 GiB` triple-indirect large-file support verified in host sparse tests).
- **exFAT removed/shelved:** Milestone 40 exFAT integration was shelved indefinitely and removed from the active repository on `2026-12-13` UTC (`2026-12-12` PST, commit `d17fef7`, `exfat=SHELVED_REMOVED`) per project owner decision, in favor of integrating **`ext3`** at an undetermined future date. Selecting any root filesystem other than `ext2` is rejected pre-write with `STATUS_NOT_SUPPORTED` and zero writes.

### 3. Emulated Network Qualification & RTL8139 RX Ring Hardening (`M36`, `M44-08`)
- Qualified **Realtek RTL8139** (`PCI 0x10EC:0x8139`, `net/ndis/ndis.c`) bridged to the M36 TCP/IPv4 socket stack (`net/tcpip/net_stack_m36.c`, static `10.0.2.15/24`) against an isolated local QEMU `-netdev socket` L2 peer (`10.0.2.2`) at `VERSION=0.4.5` (`3f562b1`, [CI Run #142](https://github.com/SEASONINREVERSES/apex-os/actions/runs/49166920501)): ARP, ICMP echo, UDP echo, TCP 3-way handshake + payload + FIN, closed-port TCP RST, unreachable endpoint bounded timeout (`10.0.2.99`) with ICMP recovery, and `-nic none` `NO_DEVICE` negative control (`31 TX / 26 RX` exact 1:1 guest/host parity, zero drops/errors/leaks).
- Fixed a confirmed RTL8139 receive-ring configuration mismatch in `net/ndis/ndis.c` (`RCR` bit 7 `WRAP=1` `0x0000008FU` → `WRAP=0` `0x0000000FU` with checked `uint32_t` ring-advance arithmetic) so hardware DMA wraps modulo `8,192` bytes to match `NdisPollReceiveFrame()`, backed by an 18×500-byte ordinary UDP boundary-crossing regression (`wrap_idx=13`, `start_off=7740`, `end_off=100`, `post_wrap_ok=4`, `status=OK`) verifying payload integrity, `CAPR`/`CBR` pointer advancement, and subsequent post-wrap frame delivery.

### 4. Emulated Audio Qualification — Playback-Only (`M37`, `M44-09`)
- Qualified **Intel 82801AA ICH AC'97** (`PCI 0x8086:0x2415`, `drivers/audio/ac97_hw_m44.c` + M37 PCM mixer) **playback-only** at `48,000 Hz`, stereo, `S16_LE` under QEMU `-audiodev wav` at `VERSION=0.4.5` (`3f562b1`, [CI Run #142](https://github.com/SEASONINREVERSES/apex-os/actions/runs/49166920501)): Hann-windowed Goertzel DFT verifying L=`440.0 Hz` (`rms=11582.11`, `iso=132.66 dB`) / R=`880.0 Hz` (`rms=11583.93`, `iso=150.35 dB`) dominant tones with zero clipping or underruns; combined software+hardware mute silence (`max_abs=0`, `rms=0.0`, `underruns=0`); and missing-device `NO_DEVICE` negative control.

### 5. Driver Foundation, Core Runtime & Audit/Provenance Controls (`M31`–`M35`, `M43`, `M44-07`–`M44-14`)
- 3-tier CI workflow architecture (`ci.yml`, `nightly.yml`, `release-candidate.yml`), ReactOS reference pin (`9425bc517909906e8299c99653e2558c618a48bd`), unmodified ReactOS `drivers/base/null/null.c` (`GPL-2.0-or-later`) M32 proof port, M33 `GdiSurf`/`UserWm`, M35 runtime/loader/config host and guest tests, and `tools/verify_m31_reuse_controls.py` (`active=6, candidates=12, imported_candidates=1, sentinel=OK`, `8/8` self-test).
- Parameterized `tools/verify_m43_release_audit.py` with required `--expected-version`, `public/include/apex_types.h` macro matching, `--require-elf` (hard-failing instead of `SKIP_NO_ELF`), `--release-notes`, and `--checksums` verification (`10/10` negative self-tests); parameterized bundle and qualification scripts (`tools/build_release_bundle.py`, `tools/run_m30_qualification.py`, `tools/verify_qemu_log.sh`, `tools/run_m44_boot_e2e.py`) and wired cached, OpenPGP-verified GNU GRUB `2.14` into `release-candidate.yml`.
- Preserved core `331`-export PE32+ DLL surface (`KERNEL32`, `MSVCRT`, `USER32`, `GDI32`, zero `KeUserModeCallback`), `15` audited MinGW-w64 PE32+ images (`649` imports resolved cleanly), pinned unmodified upstream CLI utilities (`XXD.EXE` `v9.1.1616`, `MINIGZIP.EXE` `v1.3.2`, `MD2HTML.EXE` `v0.6.0`), `APEX DOC STUDIO` (`EXTM28.EXE`), and zero i386 source deletions (standalone i386 remains deprecated and frozen at `i386-freeze-v0.2.38c`).
- Added authoritative `docs/M44_CAPABILITY_MATRIX.md`, `docs/CREDITS.md`, and finalized `docs/M44_RELEASE_CLOSEOUT_REPORT.md`; reconciled `third_party/UPSTREAM_MANIFEST.json`, `THIRD_PARTY_LICENSES.md`, `docs/UPSTREAM_INVENTORY.md`, and top-level docs.

## Explicitly NOT Included in `v0.4.5`

- **No upstream Qt libraries or KDE code** (deferred to `v0.5.0`; `lib/apex_compat/qt_widgets_m39.c` is a frozen internal Apex-native prototype; no claim of upstream Qt/QPA qualification).
- **No upstream Wine DLL binaries** (deferred to `v0.5.0`; `lib/apex_compat/wine_dll_m38.c`, `shlwapi_m38.c`, and `version_m38.c` are internal Apex-native prototypes covering narrow test contracts; no claim of Wine DLL qualification).
- **No exFAT support** (shelved indefinitely and removed) and **no `ext3`/`ext4` journaling** (`ext3` is future work).
- **No audio capture or hardware full-duplex audio** (playback-only in `v0.4.5`).
- **No Intel e1000 PCI/MMIO hardware driver, on-wire DHCPv4/DNS, IPv6, TLS, or general Internet qualification.**
- **No UEFI/GPT boot, SMP, AHCI/NVMe/virtio/USB, 32-bit PE32 execution on AMD64, or physical bare-metal hardware claim.**

## Known Limitations

- **Graphics & UI cosmetics (deferred):** Fixed `800x600x32` Bochs BGA mode; minor pre-existing text clipping/alignment/overlap issues in desktop/Doc Studio chrome (`APEX DOC STUDI`, `MINIGZP`, `XXD` alignment shift, and Welcome window overlap) do not block operation or persistence and are deferred.
- **Desktop ergonomics:** `Alt+Tab` cycles desktop shell windows (modal built-in and Ring 3 PE64 apps hold focus until closed); relative PS/2 mouse only; taskbar Clock displays raw CMOS RTC labeled `UTC`.
- **Installer topology, progress loop & rollback:** Legacy BIOS (`i386-pc`) MBR only; fixed FAT32 + `ext2` layout (`ext2` root max `4,728,832` sectors = `2,309 MiB`); E2E install uses a two-IDE-disk topology (`source_media.img` attached writable and checked unchanged via host before/after SHA-256 because QEMU rejects `readonly=on` on `if=ide,media=disk`); framebuffer progress updates are synchronous and stage-driven with no concurrent installer input handling during active disk writes; no cancellation rollback after disk writes begin (disclosed honestly on error/exit screens).
- **Emulated network scope:** Qualified only for Realtek RTL8139 static IPv4 (`10.0.2.15/24`) in headless QEMU `10.2.1` against an isolated `-netdev socket` loopback L2 peer within the tested scope (including 8 KiB RX ring wrap).
- **Audio mute scope:** Playback-only emulated Intel ICH AC'97; muted qualification exercises the combined software-mixer zeroing plus AC'97 codec mute path (no separate hardware-only mute register sub-run).
- **FAT32 filenames:** Runtime/user FAT32 partition supports strict 8.3 filenames only.

## Provenance & GPL Corresponding Source Plan (Pre-Publication)

*Note: This section documents engineering release steps and repository contents only; it is not legal advice. Complete corresponding-source obligations for **all** redistributed GPL components must be confirmed prior to Phase E publication.*

- **GNU GRUB `2.14` (`GPL-3.0-or-later`, §6(d)):** Published `v0.4.5` binary archives/ISOs embedding GNU GRUB `2.14` stages (`grub_boot.bin` `440` B, `grub_core.img` `333,824` B) will be accompanied on the same GitHub Release page by:
  - `COPYING.GPL-3.0` (`35,147` B, SHA-256 `8ceb4b9ee5adedde47b31e975c1d90c73ad27b6b165a1dcd80c7c545eb65b903`)
  - Unmodified **`grub-2.14.tar.xz`** (`7,725,668` B, SHA-256 `bc8d3c73535b8838d8c8e2654d73edc4e6ae8c8acdb45d5df5dc9a1547446d43`)
  - Detached signature **`grub-2.14.tar.xz.sig`** (`566` B, SHA-256 `f933ac49593f3459f6b99fcdd54d2fd05d7dd0e3fe5828c0151e801b92b7404a`; OpenPGP direct primary-key `VALIDSIG BE5C23209ACDDACEB20DB0A28C8189F1988C2166`, Daniel Kiper, `2026-01-14T19:02:33Z`)
  - Repository build scripts and early-boot configs: `tools/fetch_m44_grub.sh`, `tools/build_m44_grub_stages.sh`, `tools/grub/grub-release-key.asc`, `tools/grub/early_rescue.cfg`, and `tools/grub/early_installed.cfg` (included in the matching repository source archive).
  - Separate historical backfill of corresponding GRUB source for the already-published `v0.4.1` ISO is tracked outside this release.
- **ReactOS `null.c` (`GPL-2.0-or-later`):** Unmodified 217-line source (`6,282` B, SHA-256 `56bfca7c575bfa800ad24ebea44ecb01a6823ca8543664344c5f0ebfeca17535`, pinned ReactOS commit `9425bc517909906e8299c99653e2558c618a48bd`, linked into `apex_krnl64.elf` via `-DDriverEntry=RosNullDriverEntry`) is included in-tree at `third_party/imported/ros-null-drv/null.c` alongside `NOTICE.txt` (`1,770` B). Prior to Phase E publication, ensure the matching complete corresponding source archive for the kernel binary is available alongside the release (linking explicitly to artifact-producing commit `3f562b184a11a08fe08ff64e948ea20438e1b1ef` in addition to any tagged Phase D doc-only commit). **Pre-publication flag for owner/legal confirmation:** no verbatim `COPYING.GPL-2.0` license text file currently exists at the repository root (`third_party/imported/ros-null-drv/NOTICE.txt` links to `https://www.gnu.org/licenses/old-licenses/gpl-2.0.txt` and cites ReactOS top-level `COPYING` at `9425bc517909906e8299c99653e2558c618a48bd`).
- **Full notices:** See `THIRD_PARTY_LICENSES.md`, `third_party/UPSTREAM_MANIFEST.json`, `COPYING.GPL-3.0`, and `docs/CREDITS.md`. Source-informed independent MIT code is documented transparently and is not labeled "clean-room" (Work Order §24.8).

## Designated Candidate Artifacts & Checksums (`3f562b1` — Unpublished)

| Item | Value |
| :--- | :--- |
| Candidate release version | `0.4.5` *(AMD64 Developer Preview)* |
| Designated artifact-producing commit | `3f562b184a11a08fe08ff64e948ea20438e1b1ef` (`m44-release-readiness`, `2026-12-13T21:34:46Z`; Phase B progression `a43c44f` → `3f562b1`). Phase D doc-only finalization lands in a subsequent commit touching zero code, workflow, script, or bundled-input files and retains `3f562b1` as the artifact-producing commit. |
| Release Candidate workflow run (**sole designated binary bundle**) | [RC Run #5](https://github.com/SEASONINREVERSES/apex-os/actions/runs/49166917593) (`expected_version=0.4.5`, `3f562b1`) — **PASS (`20` passed / `0` skipped / `0` failed API; job `2m 34s`, workflow `2m 38s`, `2026-12-13T21:34:49Z`–`21:37:27Z`)**. *Failed predecessor:* [RC Run #4](https://github.com/SEASONINREVERSES/apex-os/actions/runs/49163969297) on `a43c44f` (`13/6/1` API, step 12: `make ARCH=amd64 clean` deleted `build/rc/` metadata; kernel double-build already matched `68a62d49...`). |
| Fast Gate CI workflow run (corroborating `0.4.5` qualification) | [CI Run #142](https://github.com/SEASONINREVERSES/apex-os/actions/runs/49166920501) (`3f562b1`) — **PASS (`53` passed / `2` skipped manual i386 checks / `0` failed API; job `6m 06s`, workflow `6m 11s`, `2026-12-13T21:34:51Z`–`21:41:02Z`)**. *Predecessor:* [CI Run #141](https://github.com/SEASONINREVERSES/apex-os/actions/runs/49163966229) on `a43c44f` — PASS (`53/2/0` API). |
| Phase A pre-version predecessor *(distinct; not substituted)* | `6b8a45cad8716fa5e98a31f48572b0f08cea4f0b` (`VERSION=0.4.1`) — [CI Run #140](https://github.com/SEASONINREVERSES/apex-os/actions/runs/49162031099) PASS (`53/2/0` API); *failed predecessor:* `0f4ca07` [CI Run #139](https://github.com/SEASONINREVERSES/apex-os/actions/runs/49119449204) (`48/6/1` API). |
| Independent review recommendation | **GPT-6.2 Sol (`2026-12-13`):** Phase B accepted on reported evidence (did not independently download or rehash artifacts); recommends **`GO WITH OWNER-APPROVED LIMITATIONS`** (recommendation only, not authorization to merge, tag, or publish). |
| GitHub Actions candidate bundle (`RC Run #5`) | `rc-release-bundle-v0.4.5` (`5,070,021` bytes, `sha256:a9fa99452fed5e27631876181585717637793da568a4359ee213fa0e95b0acaf`) |
| GitHub Actions provenance archive (`RC Run #5`) | `rc-qualification-artifacts-v0.4.5` (`8,496` bytes, `sha256:dcaa50746f0cbbf672c24b8a82d901515df5eea816a49cf49cc2b577767f47d4`) |
| Non-substitute CI bundle note (`CI Run #142`) | CI Run #142 `m30-release-bundle` (`5,070,094` bytes, `sha256:963f2023007f5207b1d6f3c3f71ade9f1064a5a6ed5ecf84b1f1310ac5cf1bad`, ISO `096e454d67e75f886440d26251cc83979e0130667b3f77d1b0da845c429a6316`) corroborates qualification at `3f562b1` and is **NOT** a substitute for RC Run #5's `rc-release-bundle-v0.4.5`. |
| Publication status | **UNPUBLISHED** — awaiting separate explicit Phase E owner sign-off, upload verification against RC Run #5 checksums, corresponding-source confirmation, and post-download SHA-256 verification (`M44-T12`). |

### Verbatim `apex-os-v0.4.5-SHA256SUMS.txt` (`RC Run #5`, `3f562b1`)

```text
b85e821ffb76e65b00eab9de6fffaf67927d8eca1209d5a48639344afea4347b  apex-os-v0.4.5-amd64.iso
243d4025fbe2fe9075dd39fd486520a9f0ccc209a4070284dfade0573857eef1  apex-os-v0.4.5-amd64.tar.gz
777db715d7485585b2afe353c6ebdc894b0dc9ccf082432f3d0a4ff9d0fb20bf  apex-os-v0.4.5-amd64.zip
369fdb099b470219ec6fc72b81ef6055437a9f63c2fd555a1398d9d361e3c475  apex-os-v0.4.5-disk-template.img
```

### Verbatim `build/rc/double_build_sha256.txt` (`RC Run #5`, `3f562b1`)

```text
double_build_sha256=68a62d4912c02fd4c3491bfe6067d87237988e3b8a403ec20a0237ea1e659d20
```

*Kernel vs. ISO reproducibility:* Reproducibility is verified for **byte-identical kernel builds** on the same runner/toolchain (4-way byte-identical `apex_krnl64.elf` across RC Run #4, RC Run #5 build #1, RC Run #5 build #2, and CI Run #142's installed `/apex/bin/apex64.elf`) and deterministic GRUB `2.14` `i386-pc` boot stages (`grub_boot.bin`, `grub_core.img`) — **not** byte-identical ISOs or compressed archives. RC Run #5's ISO (`b85e821ffb76e65b00eab9de6fffaf67927d8eca1209d5a48639344afea4347b`) and CI Run #142's ISO (`096e454d67e75f886440d26251cc83979e0130667b3f77d1b0da845c429a6316`) have differing SHA-256 hashes; no normalized ISO diff has been run to isolate the exact cause(s) of that difference. See `docs/M44_RELEASE_CLOSEOUT_REPORT.md` §5 for the full 5-layer breakdown.

### Verbatim `build/rc/toolchain_versions.txt` (`RC Run #5`, `3f562b1`)

```text
commit=3f562b184a11a08fe08ff64e948ea20438e1b1ef
version=0.4.5
date_utc=2026-12-13T21:35:20Z
gcc=gcc (Ubuntu 15.2.0-16ubuntu1) 15.2.0
mingw=x86_64-w64-mingw32-gcc (GCC) 13-win32
nasm=NASM version 3.01
qemu=QEMU emulator version 10.2.1 (Debian 1:10.2.1+ds-1ubuntu3.4)
python3=Python 3.14.4
grub-mkrescue=grub-mkrescue (GRUB) 2.14-2ubuntu2.1
xorriso=xorriso 1.5.6 : RockRidge filesystem manipulator, libburnia project.
pinned_grub_mkrescue=/home/runner/work/apex-os/apex-os/third_party/grub-2.14-prefix/bin/grub-mkrescue (GRUB) 2.14
```

*Note:* The `grub-mkrescue` line records the runner's distro-installed binary (`2.14-2ubuntu2.1`), which was **not** used to master the RC ISO; the bundle script invoked the pinned, OpenPGP-verified upstream GNU GRUB `2.14` binary recorded in `pinned_grub_mkrescue` (`third_party/grub-2.14-prefix/bin/grub-mkrescue`).
