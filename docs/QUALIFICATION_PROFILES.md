# Paragon OS — Qualification Profiles & Target Matrix (`v0.4.5` Published / Post-M45 & Unreleased M46)

This document separates the **published `v0.4.5` QEMU qualification profiles** from **post-release M45 container/CI profiles**, **unreleased M46 display profiles (open PR #2)**, and **deferred `v0.5.0` targets**.

## 1. Qualified Host, CI & Container Toolchains

| Environment | OS / Runner | Key Tool Versions / Notes | Capabilities |
| :--- | :--- | :--- | :--- |
| **WO 7 Digest-Pinned Offline Build Container (`release-candidate.yml`)** | `ghcr.io/seasoninreverses/apex-os-build@sha256:b725d44aa8be14a2413cf87c458ecbd2fcff080c9c7c076d110a24d703eab596` (`--network=none`) | `gcc 15.2.0`, GNU `ld 2.46`, **GNU Make `4.4.1`** (`4.3+` required post-M45), `x86_64-w64-mingw32-gcc 13-win32`, `NASM 3.01`, `Python 3.14.4`, `xorriso 1.5.6`, `mtools 4.0.49`, `dosfstools` | Hermetic offline clean double-build proving byte-identical kernel ELF, ISO, disk template, `.tar.gz`, and `.zip` (post-M45 RC runs) |
| **GitHub Actions Host Runners (`ci.yml`, `nightly.yml`, `release-candidate.yml` Job 2, `m45-chunk2.yml`, `m45-wo8-qt-qual.yml`)** | `ubuntu-latest` / `ubuntu-26.04` (`x86_64`) + `windows-latest` (WO 4 / WO 8) | `qemu-system-x86_64` (e.g., QEMU `10.2.1` on RC Job 2), `gcc`, `gcc-multilib`, `mingw-w64`, `nasm`, `grub-pc-bin`, `xorriso`, `mtools`, `dosfstools`, `e2fsprogs`, `python3` + `Pillow` + `PyYAML`; MSYS2 MINGW64 + Qt `5.15.19` on `windows-latest` | Full host/ASan+UBSan/`-m32` suites, live QEMU multi-boot QMP & oracle qualification, WO 6 lifecycle gate, Windows reference parity |
| **Local / Offline Developer Build (Post-M45)** | Linux `x86_64` (Ubuntu `22.04+` / Debian `12+`) | **GNU Make `4.3+` required** (for `Makefile` grouped targets `&:`), `gcc`, `gcc-multilib`, `mingw-w64`, `nasm`, `qemu-system-x86_64`, `mtools`, `dosfstools`, `e2fsprogs`, `grub-pc-bin`, `xorriso` | Source build & local QEMU/host verification *(Termux Make `4.3+` build remains deferred to M50 qualification)* |

## 2. Published `v0.4.5` QEMU Qualification Scope

Published **`v0.4.5`** ([Release `v0.4.5`](https://github.com/SEASONINREVERSES/paragon-os/releases/tag/v0.4.5)) is qualified strictly within the QEMU profiles below — **not** bare-metal PCs, physical GPUs, live Internet networking, or audio capture.

| Dimension | Qualified `v0.4.5` Configuration | Evidence & Claim Boundary |
| :--- | :--- | :--- |
| **Emulator & Machine** | `qemu-system-x86_64 -machine pc -cpu qemu64 -m 256M` | Active across `launch-apex-os.sh`, Fast Gate, Nightly, and RC |
| **ISO Preview Boot** | Legacy BIOS + GRUB2 Multiboot ISO (`apex-os-v0.4.5-amd64.iso`), `apex_mode=release\|diag\|test`, `16 MiB` IDE raw MBR + strict-8.3 **FAT32** runtime disk (`fsck.fat -n` clean) | Non-destructive preview & **APEX DOC STUDIO** persistence (`M30`) |
| **Independent ISO-Detached Installed Boot** | Unmodified GNU GRUB `2.14` (`GPL-3.0-or-later`, SHA-256 + OpenPGP primary-key verified) installed onto disposable VM disk: Partition 1 FAT32 boot/GRUB + Partition 2 **`ext2`** (sole supported bootable root; `exFAT` shelved/removed) | Qualified in CI by 3-VM cold-boot E2E (`M44-04`, `tools/run_m44_boot_e2e.py`, `fsck.fat=0`, `e2fsck=0`) + interactive GUI installer QMP (`M44-06`, 5 scenarios / 16 PNGs) |
| **Display & Input** | `-vga std` (Bochs BGA `800×600×32` XRGB8888, double-buffered), PS/2 keyboard (`IRQ1`) + relative PS/2 mouse (`IRQ12`) | Active in `v0.4.5` and M45 `main` (required WO 6 baseline) |
| **Networking (Isolated-Peer UDP RTL8139 Only)** | `-device rtl8139` (`0x10EC:0x8139`, `RCR=0x0000000F` `WRAP=0` modulo-8192 RX ring) paired with isolated test peer | Qualified in CI for **isolated-peer UDP only** (`M44-08`, incl. `18 × 500 B` UDP RX ring-wrap + `-nic none` negative). **No Ring 3 Winsock TCP/DNS/DHCP, `e1000`, on-wire DHCPv4/DNS, or live Internet qualification.** |
| **Audio (Playback-Only AC'97)** | `-device AC97,audiodev=a0` (`0x8086:0x2415`) with `-audiodev wav` verification (48 kHz stereo `S16_LE`) | Qualified in CI (`M44-09`, tone DFT, combined-mute silence, missing-device negative). **Playback-only; audio capture / full-duplex deferred.** |
| **Serial, Exit Oracle & Automation** | COM1 `0x3F8` (`115200 8N1`), `-device isa-debug-exit,iobase=0xf4,iosize=0x04` (`rc=33` pass / `rc=35` fail), QMP Unix socket (`screendump` PPMs + PS/2 input) | Active across all automated QEMU gates |

## 3. Post-Release M45 & Unreleased M46 Profiles

- **M45 WO 6 Mandatory RC Profile (merged on `main` `104667f`):** Runs on the exact immutable RC bundle (`-vga std` BGA `800×600×32`) with disposable `\QUAL\` fixture staging (`W6LIFE.EXE`, `W6CHLD.EXE`, `W6GRND.EXE`, `W6FLT.EXE`; `\APEX\` 14 files untouched), proving 6 steady-state cycles + `#PF` (`CR2=0x1000`) zero-leak teardown (`POOL64_SIZE` `2 MiB`) + same-boot BGA Start-menu delta + independent `\APEX\EXTM28.EXE` clean exit (`docs/WO6_LIFECYCLE_CONTRACT.md`).
- **M45 WO 8 Scoped PE Qt Profile (merged on `main` `104667f`):** Windows reference (`windows-latest`, MSYS2 MINGW64 Qt `5.15.19`, `WO8QT.EXE` + `qwindows.dll`) passed all 5 criteria; Paragon OS probe stopped cleanly at `loader` before entry under strict `\QUAL\` staging (`docs/WO8_PE_QT_QUALIFICATION_CONTRACT.md`).
- **Unreleased M46 Display Profiles (open PR #2 / `m46-virtio-gpu-2d` only — NOT in published `v0.4.5`):**
  - **Primary M46 target:** `-device virtio-gpu-pci` (Virtio 1.0 PCI `0x1AF4:0x1050`, 2D-only `800×600×32` `B8G8R8X8_UNORM`, no `VIRGL` 3D, no `EDID`/dynamic resize). Validated in [M46 Run `49866969791`](https://github.com/SEASONINREVERSES/paragon-os/actions/runs/49866969791) (`f76d811`) for `M46-T01`–`T05` (`W6LIFE.EXE` + `W6FLT.EXE` + same-boot Start-menu delta `50,466` px; independent post-fault `EXTM28.EXE` launch & clean exit on `virtio-gpu` is **`unverified`**).
  - **Fallback paths:** `-vga std` without `virtio-gpu-pci` (`M46-T06`, `fallback_reason=no_device`) and `-device virtio-gpu-pci -vga std` with `apex_virtio_gpu=fail` (`M46-T07`, `fallback_reason=init_failed`), both verified in Run `49866969791`.
  - **Explicit exclusions:** No 3D acceleration, no dynamic mode resize, and no physical-GPU qualification.

## 4. Deferred `v0.5.0` & Post-`v0.5.0` Targets

- **M47 (Next / Not Started):** Larger disposable FAT32 qualification volume with read-only VFAT LFN support (`\APEX\` anti-shadowing), page-backed VMM mapping `> 2 MiB`, real-conflict base relocations, `DllMain`/TLS, and guest `.pdata`/SEH unwind.
- **M48 (Planned; Mandatory Stop/Go):** Reproducibly built, pinned upstream Wine PE64 DLLs (`LGPL-2.1-or-later`) superseding the internal M38 prototype.
- **M49 (Qualified):** Unmodified Windows PE64 upstream ICU-free Qt `5.15.2` (`WO8QT.EXE` + `platforms/qwindows.dll`) over Wine `10.0` DLLs and `15` MIT Tier 2 DLLs on both BGA `800x600x32` and pure `virtio-gpu` 2D with same-boot `gui-release` desktop recovery (`0` leaks).
- **Other Deferred Hardware/FS Targets:** Hardware `e1000`, on-wire DHCPv4/DNS, live Internet networking, audio capture / full-duplex audio, `ext3`, and PE32-on-AMD64 (`docs/PE32_ON_AMD64_COMPATIBILITY_PLAN.md`). **exFAT is shelved indefinitely and removed (`exfat=SHELVED_REMOVED`).**
