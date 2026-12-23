# Paragon OS `v0.4.5` — Quick Start Guide

This guide walks through downloading, verifying, booting, and using the published **[Paragon OS `v0.4.5` (AMD64 Developer Preview)](https://github.com/SEASONINREVERSES/paragon-os/releases/tag/v0.4.5)** VM release bundle.

> **Scope note:** `v0.4.5` is a QEMU virtual machine developer preview — **not** a bare-metal PC OS. It has **no persistent user accounts or passwords**, **no live Internet networking or Ring 3 Winsock TCP/DNS/DHCP** (QEMU RTL8139 is qualified only for isolated-peer UDP in CI), **playback-only** Intel ICH AC'97 audio, and **no upstream Wine or Qt runtime**. Keep **ISO preview mode** (this bundle) separate from **disposable VM disk installation & ISO-detached `ext2` boot** (Section 7).

## 1. Prerequisites

- **Qualified host environment:** Linux `x86_64` with QEMU (`qemu-system-x86_64`), e.g.:
  - Debian / Ubuntu: `sudo apt install qemu-system-x86`
  - Fedora: `sudo dnf install qemu-system-x86`
  - Arch Linux: `sudo pacman -S qemu-system-x86`
- **Windows hosts:** A convenience launcher (`launch-apex-os.bat`) is included in the bundle, but it is **not** tested on a Windows host in automated CI.
- **Tested VM specification (published `v0.4.5` ISO preview):** QEMU `pc` machine, `qemu64` CPU, `256M` RAM, `-vga std` (BGA `800x600x32`), IDE primary disk (`16 MiB` raw MBR + strict-8.3 FAT32 runtime volume), IDE CD-ROM (`apex-os-v0.4.5-amd64.iso`), COM1 serial `115200 8N1`.
  - *Building from source (post-M45 `main`)* additionally requires **GNU Make `4.3+`**; see [`../README.md`](../README.md).

## 2. Download, Verify & Extract (`v0.4.5`)

Download either `apex-os-v0.4.5-amd64.tar.gz` or `apex-os-v0.4.5-amd64.zip` together with `apex-os-v0.4.5-SHA256SUMS.txt` from [Release `v0.4.5`](https://github.com/SEASONINREVERSES/paragon-os/releases/tag/v0.4.5). *(Standalone `apex-os-v0.4.5-amd64.iso`, `apex-os-v0.4.5-disk-template.img`, and GPL corresponding-source archives verified by `apex-os-v0.4.5-SOURCE-AND-PROVENANCE-SHA256SUMS.txt` are also published on the same release page.)*

1. Verify the downloaded archive:
   ```bash
   sha256sum -c --ignore-missing apex-os-v0.4.5-SHA256SUMS.txt
   ```
2. Extract the archive (directory paths containing spaces are supported):
   ```bash
   tar -xzf apex-os-v0.4.5-amd64.tar.gz
   cd apex-os-v0.4.5-amd64
   ```
   *(Or `unzip apex-os-v0.4.5-amd64.zip && cd apex-os-v0.4.5-amd64`.)*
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
- Copies `apex-os-v0.4.5-disk-template.img` to a separate writable `apex-os-work.img` (or a custom path passed via `--work-disk PATH`).
- Prints the exact paths of the ISO, pristine template, and writable working disk.
- Leaves `apex-os-v0.4.5-disk-template.img` untouched.
- Never silently overwrites an existing `apex-os-work.img` on later launches.

Useful launcher options (`./launch-apex-os.sh --help`):
- `--work-disk PATH` — Use a custom writable working disk path (default: `<bundle>/apex-os-work.img`).
- `--memory SIZE` — Guest RAM size (default: `256M`).
- `--display MODE` — QEMU display backend (`default`, `gtk`, `sdl`, `none`).
- `--headless` — Boot without graphical display (`-display none -vga none`) straight to COM1 serial.
- `--serial-log PATH` — Mirror COM1 serial output to `PATH` (otherwise `stdio`).
- `--dry-run` — Prepare/check the working disk and print the exact QEMU command without booting.
- `--qemu BIN`, `--iso PATH`, `--template PATH`, `--qmp-sock PATH`, `--extra-arg ARG`, `--version`.

At the 3-second GRUB2 menu, leave the default selection (`Paragon OS v0.4.5 (AMD64 Developer Preview)`, hotkey `r`, `apex_mode=release`). Paragon OS checks the 10 required runtime files under `\APEX\`, displays a brief zero-delay static splash card, and opens the graphical desktop directly — **with no setup wizard, no login password, and no automatic regression test writes**.

## 4. Featured Application Walkthrough (**APEX DOC STUDIO**)

1. Confirm the bottom-right taskbar badge reads **`PARAGON OS v0.4.5`** (with clickable UTC CMOS clock chip). Two informational windows open on the desktop: **Welcome** and **System Status** (`10/10 REQUIRED FILES OK`).
2. Click **APEX** (bottom-left Start button, or press `Win` / `Ctrl+Esc`) → **About v0.4.5** to confirm version, architecture, license, and bundled component details. Press `Esc` or click `[X]` to close.
3. Click **APEX** → **Doc Studio (PE64)** (`\APEX\EXTM28.EXE`).
4. In the preset list, click row 2 (`GFM+ZLIB+XXD`).
5. Click the **Tag** text field and type a short tag (for example `v045ok`).
6. Click **Run Pipeline**. DOC STUDIO executes three unmodified upstream C utilities over real blocking pipes:
   - `MD2HTML.EXE` (`md4c v0.6.0`) converts `\APEX\M27DOC.MD` (`3,225 B`) into `4,915 B` of GitHub-Flavored Markdown HTML.
   - `MINIGZIP.EXE` (`zlib v1.3.2`) compresses the HTML into a `2,086 B` gzip stream and round-trip decompresses it to verify fidelity.
   - `XXD.EXE` (`vim v9.1.1616`) builds a `204 B` hex dump header preview of the first 48 bytes.
   - The status swatch switches from steel-idle to teal-processed and all three stage badges turn green.
7. Click **Save C:\M28**. DOC STUDIO writes five strict-8.3 files (`DOC.HTM`, `DOC.GZ`, `HDR.HEX`, `NOTE.TXT`, `STATE.TXT`) to your writable FAT32 working disk and switches the swatch to emerald-saved.
8. Optional error-path check: click **Bad Input** to invoke `MD2HTML.EXE` on a missing file (`\M28\MISSING.MD`); DOC STUDIO displays crimson error feedback cleanly without crashing or corrupting saved files.
9. Close DOC STUDIO by clicking its `[X]` button (or `Alt+F4`). The desktop restores with zero leaked resources.

## 5. Cold Reboot & Verify Persistence

1. On the desktop, click **APEX** → **Exit to Serial** (or press `Esc`).
2. At the `apex64-krnl>` serial prompt, type `shutdown` and press `Enter`.
3. Run `./launch-apex-os.sh` again. Verify the launcher prints `Reusing existing working disk (not overwritten)`.
4. Open **APEX** → **Doc Studio (PE64)** and click **Reopen Saved**.
5. DOC STUDIO reloads all five files from `C:\M28\`, recomputes IEEE CRC-32 checksums against `STATE.TXT`, restores your typed tag, and turns the swatch gold-reopened.

## 6. Backing Up & Resetting Your Working Disk

**Before resetting any working disk:**
1. **Identify the exact target disk path** (default: `./apex-os-work.img`, or the custom path passed to `--work-disk`). Run `./launch-apex-os.sh --dry-run` if unsure which file will be touched.
2. **Back up the working disk first** if you want to keep saved files in `C:\M28\`:
   ```bash
   cp -p apex-os-work.img apex-os-work.img.bak
   ```
3. To intentionally discard saved files and recreate the working disk from the pristine template, **both** `--reset-disk` and `--force` are required:
   ```bash
   ./launch-apex-os.sh --reset-disk --force
   ```
   Omitting `--force` causes the launcher to refuse with a non-zero exit code.

## 7. ISO Preview vs. Disposable VM Disk Installation & ISO-Detached `ext2` Boot

- **ISO preview (this bundle):** Boots `apex-os-v0.4.5-amd64.iso` with the `16 MiB` writable strict-8.3 **FAT32** runtime working disk (`\APEX\` and `\M28\`). Non-destructive; no installation required.
- **Disposable VM disk installation & ISO-detached `ext2` boot:** `v0.4.5` also includes an `ext2`-only installation engine (`base/setup/install_engine.c`) and 6-page graphical installer wizard (`base/setup/gui_installer.c`) that partitions a **disposable VM target disk** into MBR Partition 1 (FAT32 boot/GRUB `2.14`) + Partition 2 (**`ext2`**, the sole supported bootable root filesystem; `exFAT` is shelved/removed) and boots independently with the ISO detached. In CI, this path is qualified on disposable VM images by `tools/run_m44_qmp.py` (M44-06) and `tools/run_m44_boot_e2e.py` (M44-04, 3-VM cold-boot E2E with `fsck.fat`/`e2fsck`). Never point the installer at a real host disk.

## 8. Diagnostic Serial Shell, Headless Mode & Unreleased M46 Display Notes

- **Diagnostic mode:** Press **`d`** at the 3-second GRUB2 menu to boot `apex_mode=diag` directly into `apex64-krnl>` with zero disk writes. Useful commands: `version`, `release-check`, `clock`, `ls`, `mem`, `disk`, `gui-release`, `help`, `shutdown`.
- **Headless mode & serial capture:** Run `./launch-apex-os.sh --headless` to boot without a graphical window (`-vga none -display none`) straight into the serial fallback console, or pass `--serial-log apex-serial.log` to capture COM1 output alongside a graphical session.
- **Unreleased M46 display modes (open PR #2 / `m46-virtio-gpu-2d` only — NOT in published `v0.4.5`):** Unreleased M46 adds QEMU PCI `virtio-gpu-pci` 2D (`800x600x32`, `-device virtio-gpu-pci`) with automatic BGA fallback (`apex_virtio_gpu=off` / `apex_virtio_gpu=fail` kernel command-line diagnostics). Published `v0.4.5` uses BGA (`-vga std`) only; neither `v0.4.5` nor M46 qualifies 3D acceleration, dynamic mode resize, or physical GPUs.

See [`TROUBLESHOOTING.md`](TROUBLESHOOTING.md) if anything behaves unexpectedly.
