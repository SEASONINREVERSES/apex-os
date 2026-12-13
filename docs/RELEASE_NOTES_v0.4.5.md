# Apex OS `v0.4.5` (AMD64 Developer Preview) — Release Notes

> **DRAFT — Phase B Candidate (`VERSION=0.4.5` on `m44-release-readiness`, `2026-12-13` UTC).**
> Phase A (`VERSION=0.4.1`) closed green at `6b8a45c` ([CI Run #140](https://github.com/SEASONINREVERSES/apex-os/actions/runs/49162031099), `53/2/0` API; failed predecessor `0f4ca07` [Run #139](https://github.com/SEASONINREVERSES/apex-os/actions/runs/49119449204)) and was accepted by GPT-6.2 Sol (`2026-12-13`). Per owner approval (`2026-12-13`), `VERSION` is bumped to **`0.4.5`** for candidate validation only. **`v0.4.5` has NOT yet been signed off, merged to `main`, tagged, or published.** Final commit SHA, toolchain output, CI/RC run URLs, and SHA-256 artifact checksums below will be populated strictly from `VERSION=0.4.5` candidate runs (do not substitute `0.4.1` digests).

## Release Classification & Target Retargeting

- **Proposed classification:** AMD64 Developer Preview (final classification and publication require explicit project owner approval).
- **Retargeted from `v0.5.0` to `v0.4.5`:** Per M44 Work Order §23, this release is retargeted to **`v0.4.5`** rather than `v0.5.0`. **`v0.5.0` remains deferred** until genuine upstream Qt libraries (via an Apex QPA plugin, `libqapex`) and broader Win32/NT PE64 compatibility layers are operational.
- **Preceding published prereleases:** `v0.4.0` (tag commit `ebf019b`, published `2026-12-06T13:01:38Z`) and `v0.4.1` (tag commit `8853b08`, CI Run #94, published `2026-12-06T15:05:33Z`).

## What Changed Since `v0.4.1` (M31–M44)

### 1. Real-Payload Graphical Installer & Independent BIOS Boot (`M41`, `M42`, `M44-03`–`M44-06`)
- Replaces synthetic/placeholder installation behavior with required real release kernel (`apex_krnl64.elf`) and runtime payload staging, pre-write validation, chunked post-write read-back verification, and truthful non-rollback failure reporting (`base/setup/install_engine.c`).
- Interactive 6-page GUI installer (`base/setup/gui_installer.c`) over a filtered per-window `UserWm` message queue and DejaVu bitmap text rendering, displaying the official `Ape X` 128×128 RLE logo (`FNV-1a = 0x9C3D7EE6`), `ext2`-only Disk Select with Tab/arrow focus-halo cycling, explicit wipe confirmation gate, and zero-write pre-confirmation cancellation.
- Embeds unmodified upstream **GNU GRUB `2.14`** (`i386-pc` legacy BIOS MBR bootstrap + post-MBR `core.img`, `GPL-3.0-or-later`, fetched and verified via OpenPGP primary key `BE5C23209ACDDACEB20DB0A28C8189F1988C2166`).
- Verified in Phase A pre-version headless QEMU/QMP (`VERSION=0.4.1`, `6b8a45c`, [CI Run #140](https://github.com/SEASONINREVERSES/apex-os/actions/runs/49162031099)) across:
  - 5 interactive PS/2 installer scenarios (16 PNG screenshots), including pre-write zero-write cancel, mid-write fault, 89-character `ACTIVATE` fault + unpaused retry, and missing-payload pre-write refusal.
  - 3-VM cold-boot end-to-end independent install on a disposable 292 MiB raw disk: install, **ISO-detached Boot 1** to desktop with Apex Doc Studio save + ATA `0xE7` flush, and **ISO-detached Boot 2** cold reopen with 5/5 SHA-256 parity, `fsck.fat=0`, and `e2fsck=0`.

### 2. Filesystems (`M34`, exFAT Shelved/Removed)
- **Active filesystems:** Writable strict-8.3 **FAT32** (runtime/user partition) and writable **ext2** rev 1 (sole supported bootable root partition; `> 4 GiB` triple-indirect large-file support verified in host sparse tests).
- **exFAT removed/shelved:** Milestone 40 exFAT integration was shelved indefinitely and removed from the active repository on `2026-12-13` UTC (`2026-12-12` PST) per project owner decision, in favor of integrating **`ext3`** at an undetermined future date. Selecting any root filesystem other than `ext2` is rejected pre-write with `STATUS_NOT_SUPPORTED` and zero writes.

### 3. Emulated Network Qualification & RTL8139 RX Ring Hardening (`M36`, `M44-08`)
- Qualified **Realtek RTL8139** (`PCI 0x10EC:0x8139`, `net/ndis/ndis.c`) bridged to the M36 TCP/IPv4 socket stack (`net/tcpip/net_stack_m36.c`, static `10.0.2.15/24`) against an isolated local QEMU `-netdev socket` L2 peer (`10.0.2.2`): ARP, ICMP echo, UDP echo, TCP 3-way handshake + payload + FIN, closed-port TCP RST, unreachable endpoint bounded timeout (`10.0.2.99`) with ICMP recovery, and `-nic none` `NO_DEVICE` negative control.
- Fixed a confirmed RTL8139 receive-ring configuration mismatch in `net/ndis/ndis.c` (`RCR` bit 7 `WRAP=1` `0x0000008FU` → `WRAP=0` `0x0000000FU` with checked `uint32_t` ring-advance arithmetic) so hardware DMA wraps modulo `8,192` bytes to match `NdisPollReceiveFrame()`, backed by an 18×500-byte ordinary UDP boundary-crossing regression verifying payload integrity, `CAPR`/`CBR` pointer advancement, and subsequent post-wrap frame delivery.

### 4. Emulated Audio Qualification — Playback-Only (`M37`, `M44-09`)
- Qualified **Intel 82801AA ICH AC'97** (`PCI 0x8086:0x2415`, `drivers/audio/ac97_hw_m44.c` + M37 PCM mixer) **playback-only** at `48,000 Hz`, stereo, `S16_LE` under QEMU `-audiodev wav`: Hann-windowed Goertzel DFT verifying L=440 Hz / R=880 Hz dominant tones, channel isolation, and spectral purity; combined software+hardware mute silence (`max_abs=0` on identical input waveform hash); and missing-device `NO_DEVICE` negative control.

### 5. Driver Foundation, Core Runtime & Audit/Provenance Controls (`M31`–`M35`, `M43`, `M44-07`–`M44-14`)
- 3-tier CI workflow architecture (`ci.yml`, `nightly.yml`, `release-candidate.yml`), ReactOS reference pin (`9425bc517909906e8299c99653e2558c618a48bd`), unmodified ReactOS `drivers/base/null/null.c` (`GPL-2.0-or-later`) M32 proof port, M33 `GdiSurf`/`UserWm`, M35 runtime/loader/config host and guest tests, and `tools/verify_m31_reuse_controls.py`.
- Parameterized `tools/verify_m43_release_audit.py` with required `--expected-version`, `public/include/apex_types.h` macro matching, `--require-elf` (hard-failing instead of `SKIP_NO_ELF`), `--release-notes`, and `--checksums` verification (`10/10` negative self-tests).
- Preserved core `331`-export PE32+ DLL surface (`KERNEL32`, `MSVCRT`, `USER32`, `GDI32`, zero `KeUserModeCallback`), pinned unmodified upstream CLI utilities (`XXD.EXE` `v9.1.1616`, `MINIGZIP.EXE` `v1.3.2`, `MD2HTML.EXE` `v0.6.0`), `APEX DOC STUDIO` (`EXTM28.EXE`), and zero i386 source deletions (standalone i386 remains deprecated and frozen at `i386-freeze-v0.2.38c`).
- Added authoritative `docs/M44_CAPABILITY_MATRIX.md`, `docs/CREDITS.md`, and `docs/M44_RELEASE_CLOSEOUT_REPORT.md`; reconciled `third_party/UPSTREAM_MANIFEST.json`, `THIRD_PARTY_LICENSES.md`, `docs/UPSTREAM_INVENTORY.md`, and top-level docs.

## Explicitly NOT Included in `v0.4.5`

- **No upstream Qt libraries or KDE code** (deferred to `v0.5.0`; `lib/apex_compat/qt_widgets_m39.c` is a frozen internal Apex-native prototype).
- **No upstream Wine DLL binaries** (deferred to `v0.5.0`; `lib/apex_compat/wine_dll_m38.c`, `shlwapi_m38.c`, and `version_m38.c` are internal Apex-native prototypes covering narrow test contracts).
- **No exFAT support** (shelved indefinitely and removed) and **no `ext3`/`ext4` journaling** (`ext3` is future work).
- **No audio capture or hardware full-duplex audio** (playback-only in `v0.4.5`).
- **No Intel e1000 PCI/MMIO hardware driver, on-wire DHCPv4/DNS, IPv6, TLS, or general Internet qualification.**
- **No UEFI/GPT boot, SMP, AHCI/NVMe/virtio/USB, 32-bit PE32 execution on AMD64, or physical bare-metal hardware claim.**

## Known Limitations

- **Graphics & UI cosmetics (deferred):** Fixed `800x600x32` Bochs BGA mode; minor pre-existing text clipping/alignment/overlap issues in desktop/Doc Studio chrome (`APEX DOC STUDI`, `MINIGZP`, `XXD` alignment shift, and Welcome window overlap) do not block operation or persistence and are deferred.
- **Desktop ergonomics:** `Alt+Tab` cycles desktop shell windows (modal built-in and Ring 3 PE64 apps hold focus until closed); relative PS/2 mouse only; taskbar Clock displays raw CMOS RTC labeled `UTC`.
- **Installer:** Legacy BIOS (`i386-pc`) MBR only; fixed FAT32 + `ext2` layout (`ext2` root max `4,728,832` sectors = `2,309 MiB`); no cancellation rollback after disk writes begin (disclosed honestly on error/exit screens).
- **Audio mute scope:** Muted qualification exercises the combined software-mixer zeroing plus AC'97 codec mute path (no separate hardware-only mute register sub-run).
- **FAT32 filenames:** Runtime/user FAT32 partition supports strict 8.3 filenames only.

## Provenance & GPL Corresponding Source Obligations

- **GNU GRUB `2.14` (`GPL-3.0-or-later`, §6(d)):** Published `v0.4.5` binary archives/ISOs embedding GNU GRUB `2.14` stages must be accompanied by `COPYING.GPL-3.0` and unmodified **`grub-2.14.tar.xz`** (`SHA-256: bc8d3c73535b8838d8c8e2654d73edc4e6ae8c8acdb45d5df5dc9a1547446d43`, `7,725,668` bytes) plus **`grub-2.14.tar.xz.sig`** (`SHA-256: f933ac49593f3459f6b99fcdd54d2fd05d7dd0e3fe5828c0151e801b92b7404a`, `566` bytes) hosted on the same release page/server.
- **ReactOS `null.c` (`GPL-2.0-or-later`):** Unmodified 217-line source included in-tree at `third_party/imported/ros-null-drv/null.c` with `NOTICE.txt`.
- **Full notices:** See `THIRD_PARTY_LICENSES.md`, `third_party/UPSTREAM_MANIFEST.json`, `COPYING.GPL-3.0`, and `docs/CREDITS.md`.

## Final Release Artifacts & Checksums (Pending Phase B/C)

| Item | Value |
| :--- | :--- |
| Final release version | `0.4.5` *(bumped from `0.4.1` on `m44-release-readiness` per `2026-12-13` owner approval)* |
| Qualified commit SHA | *Pending Phase B commit & Phase C qualification* |
| Fast Gate CI run | *Pending Phase C `VERSION=0.4.5` run* |
| Release Candidate workflow run | *Pending Phase C `expected_version=0.4.5` run* |
| Build environment & toolchain | *Pending Phase C `toolchain_versions.txt`* |
| `apex-os-v0.4.5-SHA256SUMS.txt` | *Pending Phase C qualified bundle — do not substitute `0.4.1` digests* |
