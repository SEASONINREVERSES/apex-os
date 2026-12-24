# Paragon OS — Qualification Profiles & Target Matrix (`v0.5.3`)

This document defines the qualified host/CI toolchains, QEMU VM execution profiles (`-machine pc` Legacy BIOS and `-machine q35` 64-bit UEFI OVMF), and future scope boundaries for **Paragon OS `v0.5.3`**.

## 1. Qualified Host, CI & Container Toolchains

| Environment | OS / Runner | Key Tool Versions / Notes | Capabilities |
| :--- | :--- | :--- | :--- |
| **WO 7 Digest-Pinned Offline Build Container (`release-candidate.yml`)** | `ghcr.io/seasoninreverses/apex-os-build@sha256:b725d44aa8be14a2413cf87c458ecbd2fcff080c9c7c076d110a24d703eab596` (`--network=none`) | `gcc`, GNU `ld`, **GNU Make `4.4.1`** (`4.3+` required), `x86_64-w64-mingw32-gcc`, `NASM`, `Python 3`, `xorriso`, `mtools`, `dosfstools` | Hermetic offline clean double-build proving byte-identical kernel ELF, ISO, disk template, `.tar.gz`, and `.zip` |
| **GitHub Actions Host Runners (`ci.yml`, `nightly.yml`, `release-candidate.yml` Job 2, `m45`–`m68`)** | `ubuntu-latest` (`x86_64`) + `windows-latest` (WO 4 / WO 8) | `qemu-system-x86_64`, `ovmf`, `gcc`, `gcc-multilib`, `mingw-w64`, `nasm`, `grub-pc-bin`, `grub-efi-amd64-bin`, `xorriso`, `mtools`, `dosfstools`, `e2fsprogs`, `gdisk`, `python3` + `Pillow` + `PyYAML`; MSYS2 MINGW64 on `windows-latest` | Full host/ASan+UBSan/`-m32` suites, live QEMU Legacy BIOS & UEFI OVMF Q35 qualification, WO 6 lifecycle gate, Windows reference parity |
| **Local Developer Build** | Linux `x86_64` (Ubuntu `22.04+` / Debian `12+`) | **GNU Make `4.3+` required** (for `Makefile` grouped targets `&:`), `gcc`, `gcc-multilib`, `mingw-w64`, `nasm`, `qemu-system-x86_64`, `ovmf`, `mtools`, `dosfstools`, `e2fsprogs`, `grub-pc-bin`, `grub-efi-amd64-bin`, `xorriso`, `gdisk` | Source build & local QEMU/host verification *(Android / Termux / mobile container hosts are explicitly out of official scope)* |

## 2. Qualified `v0.5.3` QEMU Execution Profiles

Published **`v0.5.3`** ([Release `v0.5.3`](https://github.com/SEASONINREVERSES/paragon-os/releases/tag/v0.5.3)) is qualified across the QEMU profiles below — **not** bare-metal PCs, physical GPUs, or mobile/Termux hosts.

| Dimension | Qualified `v0.5.3` Configuration | Evidence & Claim Boundary |
| :--- | :--- | :--- |
| **Legacy BIOS Profile (`-machine pc`)** | `qemu-system-x86_64 -machine pc -cpu qemu64 -m 512M` (min `256M`), GRUB `2.14` Multiboot v1 ISO, `512 MiB` writable VFAT LFN **FAT32** (`C:\`) + ATAPI ISO9660 (`D:\`) | Active across `launch-apex-os.sh`, Fast Gate, Nightly, RC, and M46–M68 suites |
| **64-Bit UEFI OVMF Profile (`-machine q35`)** | `qemu-system-x86_64 -machine q35 -cpu qemu64 -m 512M` + OVMF (`OVMF_CODE.fd`), GRUB `2.14` Multiboot2 + UEFI GOP + ACPI RSDP, SATA/AHCI (`ich9-ahci`) & NVMe (`-device nvme`) | Qualified in `m60-uefi-ovmf-boot.yml`, `m62-sata-ahci.yml`, `m63-nvme-pcie-ecam.yml`, and `m64-uefi-gpt-install.yml` |
| **Independent ISO-Detached Installed Boot** | Unmodified GNU GRUB `2.14` (`i386-pc` MBR & `x86_64-efi` GPT/ESP) onto disposable VM disk: FAT32 ESP/boot + **`ext2`** root (`exFAT` shelved/removed) | Qualified by `run_m44_boot_e2e.py` (Legacy MBR) and `run_m64_uefi_gpt_qual.py` (UEFI OVMF GPT/ESP on AHCI & NVMe; `sgdisk`, `fsck.fat`, `e2fsck`) |
| **Display & Input** | PCI `virtio-gpu-pci` 2D, UEFI GOP, or BGA (`-vga std`) at `800x600`, `1024x768`, `1280x720` (32-bpp, double-buffered); PS/2 + PCI `qemu-xhci` USB HID & MSC | 2D-only in `v0.5.3`; automatic `virtio-gpu` -> GOP -> BGA fallback |
| **Storage Controllers** | IDE ATA PIO, ATAPI CD-ROM, USB xHCI BOT/SCSI, SATA/AHCI 1.3.1, NVMe 1.4 (`MCFG`/ECAM/MSI-X), and VirtIO-SCSI 1.0+ via unified `apex_blk`/`apex_vol` | Qualified across `m59`, `m61`, `m62`, `m63`, `m64-virtio-scsi`, and `m64-uefi-gpt-install` |
| **Networking** | `-netdev user,id=net0 -device rtl8139,netdev=net0` (QEMU SLIRP TCP/IPv4, DHCPv4, ARP, RFC 1035 DNS, Ring 3 `WS2_32.DLL` & `IPHLPAPI.DLL`) | Qualified in `m53-live-internet.yml`, `m57-browser-bringup.yml`, `m66-exec-sync-hygiene.yml` |
| **Audio** | `-device AC97,audiodev=a0` (`0x8086:0x2415`, 48 kHz stereo `S16_LE`) | **Playback-only** (`M44-09`); capture / full-duplex audio is deferred |
| **Serial, Exit Oracle & Automation** | COM1 `0x3F8` (`115200 8N1`), `-device isa-debug-exit,iobase=0xf4,iosize=0x04` (`rc=33` pass / `rc=35` fail), QMP Unix socket | Active across all 28 automated CI gates |

## 3. Future 3D & OpenGL Qualification Scope

- **Software OpenGL (`v0.5.6+`):** Mesa Gallium `softpipe` PoC followed by `llvmpipe` on standard 2D framebuffers.
- **Hardware-Accelerated 3D (`v0.6.x+`):** Strictly **x86_64 Linux + KVM** QEMU hosts (`virtio-gpu-gl`, Venus+Zink primary, VirGL secondary).
- **Explicitly Out of Official Scope:** Android / Termux / mobile container hosts, unverified bare-metal GPUs, `exFAT`, and 32-bit `.sys` drivers.
