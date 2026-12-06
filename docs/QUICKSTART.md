# Apex OS `v0.4.0` — Quick Start Guide

This guide walks through downloading, verifying, booting, and using the **Apex OS `v0.4.0` (AMD64 Developer Preview)** VM release bundle.

> **Scope note:** `v0.4.0` is a developer preview shipped as a bootable QEMU virtual machine bundle. It is **not** a bare-metal OS, has **no OS installer**, has **no persistent user accounts or passwords**, and has **no live internet networking**.

## 1. Prerequisites

- **Qualified host environment:** Linux `x86_64` with QEMU (`qemu-system-x86_64`), e.g.:
  - Debian / Ubuntu: `sudo apt install qemu-system-x86`
  - Fedora: `sudo dnf install qemu-system-x86`
  - Arch Linux: `sudo pacman -S qemu-system-x86`
- **Windows hosts:** A convenience launcher (`launch-apex-os.bat`) is included in the bundle, but it is **not** tested on a Windows host in automated CI.
- **Tested VM specification:** QEMU `pc` machine, `qemu64` CPU, `256M` RAM, `-vga std` (BGA `800x600x32`), IDE primary disk (`16 MiB` raw MBR+FAT32), IDE CD-ROM (`apex-os-v0.4.0-amd64.iso`), COM1 serial `115200 8N1`.

## 2. Download, Verify & Extract

Download either `apex-os-v0.4.0-amd64.tar.gz` or `apex-os-v0.4.0-amd64.zip` together with `apex-os-v0.4.0-SHA256SUMS.txt` from the GitHub prerelease page (once published).

1. Verify the downloaded archive:
   ```bash
   sha256sum -c --ignore-missing apex-os-v0.4.0-SHA256SUMS.txt
   ```
2. Extract the archive (directory paths containing spaces are supported):
   ```bash
   tar -xzf apex-os-v0.4.0-amd64.tar.gz
   cd apex-os-v0.4.0-amd64
   ```
3. Verify the extracted bundle contents:
   ```bash
   sha256sum -c SHA256SUMS
   ```
   Every file must report `OK`.

## 3. First Boot (Non-Destructive)

Launch the VM using the bundled launcher:

```bash
./launch-apex-os.sh
```

On first launch, `launch-apex-os.sh`:
- Copies `apex-os-v0.4.0-disk-template.img` to a separate writable `apex-os-work.img` (or a custom path passed via `--work-disk PATH`).
- Prints the exact paths of the ISO, pristine template, and writable working disk.
- Leaves `apex-os-v0.4.0-disk-template.img` untouched.
- Never silently overwrites an existing `apex-os-work.img` on later launches.

At the 3-second GRUB2 menu, leave the default selection (`Apex OS v0.4.0 (AMD64 Developer Preview)`, `apex_mode=release`). Apex OS checks the 10 required runtime files under `\APEX\`, displays a brief zero-delay static splash card, and opens the graphical desktop directly — **with no setup wizard, no login password, and no automatic regression test writes**.

## 4. Featured Application Walkthrough (**APEX DOC STUDIO**)

1. Confirm the bottom-right taskbar badge reads **`APEX OS v0.4.0`**. Two informational windows open on the desktop: **Welcome** and **System Status** (`10/10 REQUIRED FILES OK`).
2. Click **APEX** (bottom-left Start button) → **About v0.4.0** to confirm version, architecture, license, and bundled component details. Press `Esc` or click `[X]` to close.
3. Click **APEX** → **Doc Studio (PE64)** (`\APEX\EXTM28.EXE`).
4. In the preset list, click row 2 (`GFM+ZLIB+XXD`).
5. Click the **Tag** text field and type a short tag (for example `v040ok`).
6. Click **Run Pipeline**. DOC STUDIO executes three unmodified upstream C utilities over real blocking pipes:
   - `MD2HTML.EXE` (`md4c v0.6.0`) converts `\APEX\M27DOC.MD` (`3,225 B`) into `4,915 B` of GitHub-Flavored Markdown HTML.
   - `MINIGZIP.EXE` (`zlib v1.3.2`) compresses the HTML into a `2,086 B` gzip stream and round-trip decompresses it to verify fidelity.
   - `XXD.EXE` (`vim v9.1.1616`) builds a `204 B` hex dump header preview of the first 48 bytes.
   - The status swatch switches from steel-idle to teal-processed and all three stage badges turn green.
7. Click **Save C:\M28**. DOC STUDIO writes five files (`DOC.HTM`, `DOC.GZ`, `HDR.HEX`, `NOTE.TXT`, `STATE.TXT`) to your writable FAT32 working disk and switches the swatch to emerald-saved.
8. Optional error-path check: click **Bad Input** to invoke `MD2HTML.EXE` on a missing file (`\M28\MISSING.MD`); DOC STUDIO displays crimson error feedback cleanly without crashing or corrupting saved files.
9. Close DOC STUDIO by clicking its `[X]` button. The desktop restores with zero leaked resources.

## 5. Cold Reboot & Verify Persistence

1. On the desktop, click **APEX** → **Exit to Serial** (or press `Esc`).
2. At the `apex64-krnl>` serial prompt, type `shutdown` and press `Enter`.
3. Run `./launch-apex-os.sh` again. Verify the launcher prints `Reusing existing working disk (not overwritten)`.
4. Open **APEX** → **Doc Studio (PE64)** and click **Reopen Saved**.
5. DOC STUDIO reloads all five files from `C:\M28\`, recomputes IEEE CRC-32 checksums against `STATE.TXT`, restores your typed tag (`preset=1 tag=v040ok`), and turns the swatch gold-reopened.

## 6. Resetting Your Working Disk

To intentionally discard saved files and start fresh from the pristine template, **both** `--reset-disk` and `--force` are required:

```bash
./launch-apex-os.sh --reset-disk --force
```

Omitting `--force` causes the launcher to refuse with a non-zero exit code.

## 7. Diagnostic Serial Shell & Headless Mode

- **Diagnostic mode:** Press **`d`** at the 3-second GRUB2 menu to boot `apex_mode=diag` directly into `apex64-krnl>` with zero disk writes. Useful commands: `version`, `release-check`, `ls`, `mem`, `disk`, `gui-release`, `help`, `shutdown`.
- **Headless mode:** Run `./launch-apex-os.sh --headless` to boot without a graphical window (`-vga none -display none`) straight into the serial fallback console.

See `docs/TROUBLESHOOTING.md` if anything behaves unexpectedly.
