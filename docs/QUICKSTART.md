# Paragon OS `v0.5.3` — Quick Start Guide

This guide walks through downloading, verifying, booting, and using the published **[Paragon OS `v0.5.3` (AMD64)](https://github.com/SEASONINREVERSES/paragon-os/releases/tag/v0.5.3)** VM release bundle. For the full operating manual (system requirements, `DISKPART.EXE`, `CMD.EXE`, M65–M68 diagnostics, and Windows PE64 debugging), see [`docs/PARAGON_OS_MANUAL.md`](PARAGON_OS_MANUAL.md).

> **Scope note:** `v0.5.3` is a QEMU virtual machine release (`-machine pc` Legacy BIOS and `-machine q35` 64-bit UEFI OVMF) — **not** a bare-metal PC OS. It runs as a single-user local session with no persistent multi-user accounts, playback-only Intel ICH AC'97 audio, and 2D-only display backends (`virtio-gpu` 2D / UEFI GOP / BGA). Keep **ISO preview mode** (this bundle) separate from **disposable VM disk installation & ISO-detached BIOS/UEFI boot** (Section 7).

## 1. Prerequisites

- **Qualified host environment:** Linux `x86_64` with QEMU (`qemu-system-x86_64`), e.g.:
  - Debian / Ubuntu: `sudo apt install qemu-system-x86 ovmf`
  - Fedora: `sudo dnf install qemu-system-x86 edk2-ovmf`
  - Arch Linux: `sudo pacman -S qemu-system-x86 edk2-ovmf`
- **Windows hosts:** A convenience launcher (`launch-apex-os.bat`) is included in the bundle, though Linux `x86_64` (`launch-apex-os.sh`) is the CI-qualified host environment.
- **Tested VM specification (`v0.5.3`):**
  - **Legacy BIOS (`-machine pc`):** `qemu64` CPU, `512M` RAM (minimum `256M`), `-vga std` (BGA) or `-vga none -device virtio-gpu-pci` (`800x600`, `1024x768`, or `1280x720` 32-bpp), `512 MiB` writable VFAT LFN FAT32 primary disk (`C:\`), read-only ATAPI ISO9660 CD-ROM (`D:\`), optional RTL8139 SLIRP NIC (`-netdev user,id=net0 -device rtl8139,netdev=net0`), PCI `qemu-xhci` USB HID/MSC, and `AC97` audio.
  - **64-bit UEFI OVMF (`-machine q35`):** OVMF firmware (`OVMF_CODE.fd`), SATA/AHCI (`ich9-ahci`) or NVMe (`-device nvme`), UEFI GOP linear framebuffer, and GPT/ESP installed-disk boot.
  - *Building from source* requires **GNU Make `4.3+`** on Linux `x86_64`; see [`../README.md`](../README.md).

## 2. Download, Verify & Extract (`v0.5.3`)

Download `apex-os-v0.5.3-amd64.tar.gz` or `apex-os-v0.5.3-amd64.zip` together with `apex-os-v0.5.3-SHA256SUMS.txt` from [Release `v0.5.3`](https://github.com/SEASONINREVERSES/paragon-os/releases/tag/v0.5.3).

1. Verify the downloaded archive:
   ```bash
   sha256sum -c --ignore-missing apex-os-v0.5.3-SHA256SUMS.txt
   ```
2. Extract the archive (directory paths containing spaces are supported):
   ```bash
   tar -xzf apex-os-v0.5.3-amd64.tar.gz
   cd apex-os-v0.5.3-amd64
   ```
   *(Or `unzip apex-os-v0.5.3-amd64.zip && cd apex-os-v0.5.3-amd64`.)*
3. Verify the extracted bundle contents:
   ```bash
   sha256sum -c SHA256SUMS
   ```
   Every file must report `OK`.

## 3. First Boot — ISO Preview Mode (Non-Destructive)

Launch the VM using the bundled launcher:

```bash
./launch-apex-os.sh
```

On first launch, `launch-apex-os.sh`:
- Copies `apex-os-v0.5.3-disk-template.img` (`512 MiB` integrated runtime with Qt `5.15.2`, Wine `10.0`, Tier 2 DLLs, and native Ring 3 apps) to a separate writable `apex-os-work.img` (or a custom path passed via `--work-disk PATH`).
- Leaves `apex-os-v0.5.3-disk-template.img` untouched and never silently overwrites an existing `apex-os-work.img` on later launches.

Useful launcher options (`./launch-apex-os.sh --help`):
- `--work-disk PATH` — Use a custom writable working disk path (default: `<bundle>/apex-os-work.img`).
- `--memory SIZE` — Guest RAM size (recommended: `512M` or `1024M`).
- `--display MODE` — QEMU display backend (`default`, `gtk`, `sdl`, `none`).
- `--headless` — Boot without graphical display (`-display none -vga none`) straight to COM1 serial.
- `--serial-log PATH` — Mirror COM1 serial output to `PATH` (otherwise `stdio`).
- `--dry-run` — Prepare/check the working disk and print the exact QEMU command without booting.
- `--qemu BIN`, `--iso PATH`, `--template PATH`, `--qmp-sock PATH`, `--extra-arg ARG`, `--version`.

At the 3-second GRUB `2.14` menu, leave the default selection (`apex_mode=release`, hotkey `r`) to boot into the 32-bpp graphical desktop, or press **`d`** (`apex_mode=diag`) to enter the `apex64-krnl>` diagnostic serial shell.

## 4. Exploring Bundled Applications & CLI (`v0.5.3`)

- **Ring 3 Shell & Desktop (`WINLOGON.EXE` + `PRGNDESK.EXE`):** Decoupled Ring 3 session supervisor and desktop shell, plus **File Explorer** (`\APEX\APEXEXP.EXE`), **Task Manager** (`\APEX\APEXTMGR.EXE`), **HTTP/1.1 Browser** (`\APEX\APEXWEB.EXE`), **`DISKPART.EXE`**, **`CMD.EXE`**, and **APEX DOC STUDIO** (`\APEX\EXTM28.EXE`, orchestrating `MD2HTML.EXE`, `MINIGZIP.EXE`, and `XXD.EXE` over blocking pipes).
- **Networking (QEMU SLIRP):** Pass `--extra-arg -netdev --extra-arg user,id=net0 --extra-arg -device --extra-arg rtl8139,netdev=net0`, then run `net-dhcp` in `apex64-krnl>` (or `IPCONFIG` in `CMD.EXE`) to acquire a `10.0.2.15` lease and test `APEXWEB.EXE` or WinSock2 PE64 apps.
- **Upstream Qt `5.15.2` & Wine `10.0`:** Pre-staged in `C:\APEX\QT5\` (`WO8QT.EXE`, `Qt5Core`/`Gui`/`Widgets`, `platforms\qwindows.dll`, `SHLWAPI.DLL`, `VERSION.DLL`, and `15` MIT Tier 2 DLLs).

## 5. Cold Reboot & Verify Persistence

1. Exit the desktop cleanly (**APEX → Exit to Serial**, or press `Esc`), then type `shutdown` at `apex64-krnl>`.
2. Run `./launch-apex-os.sh` again and confirm the launcher prints `Reusing existing working disk (not overwritten)`.
3. Files saved to `C:\` (including long-filename VFAT entries and `C:\M28\` DOC STUDIO outputs) persist across reboots and verify clean under `fsck.fat -n -v`.

## 6. Backing Up & Resetting Your Working Disk

1. Confirm the target disk path (`./launch-apex-os.sh --dry-run`; default: `./apex-os-work.img`).
2. Back up the working disk first if you want to keep saved files:
   ```bash
   cp -p apex-os-work.img apex-os-work.img.bak
   ```
3. To discard saved files and recreate the working disk from the pristine template, pass **both** `--reset-disk` and `--force`:
   ```bash
   ./launch-apex-os.sh --reset-disk --force
   ```

## 7. ISO Preview vs. Disposable VM Disk Installation (Legacy BIOS & UEFI GPT/ESP)

- **ISO preview (this bundle):** Boots `apex-os-v0.5.3-amd64.iso` with the `512 MiB` writable VFAT LFN **FAT32** runtime working disk (`C:\`) and read-only ISO9660 CD-ROM (`D:\`).
- **Disposable VM disk installation & ISO-detached boot:** Paragon OS includes the `ext2`-only installation engine (`base/setup/install_engine.c`), 6-page graphical installer (`inst-gui`), and Ring 3 **`DISKPART.EXE`** for both **Legacy BIOS MBR** (`-machine pc`) and **64-bit UEFI OVMF GPT/ESP** (`-machine q35` on SATA/AHCI or NVMe) ISO-detached cold boot via unmodified GNU GRUB `2.14`. Never point the installer or `DISKPART.EXE` at a real host disk.

## 8. Diagnostic Serial Shell & Display Modes

- **Diagnostic mode:** Press **`d`** at the GRUB `2.14` menu (`apex_mode=diag`) for `apex64-krnl>`. Key commands: `boot-info`, `mm-stats`, `pool-tags`, `exec-stats`, `locks`, `win32k-stats`, `winlogon-stats`, `disk-list`, `ahci-info`, `nvme-info`, `vscsi-info`, `net-dhcp`, `usb-info`, `cd-info`, `display-mode 1024 768`, `cmd`, `run-pe <path>`, `gui-release`, `shutdown`.
- **Display backends:** Pass `-vga none -device virtio-gpu-pci` for PCI `virtio-gpu` 2D, `-vga std` for BGA, or boot under OVMF for UEFI GOP. Use `apex_res=1024x768` or `apex_res=1280x720` on the GRUB command line (or `APEXCTL DISPLAY <w> <h>` in `CMD.EXE`) to change resolution on BGA / `virtio-gpu` 2D.

See [`TROUBLESHOOTING.md`](TROUBLESHOOTING.md) and [`PARAGON_OS_MANUAL.md`](PARAGON_OS_MANUAL.md) if anything behaves unexpectedly.
