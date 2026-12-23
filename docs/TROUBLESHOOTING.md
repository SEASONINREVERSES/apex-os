# Paragon OS `v0.4.5` — Troubleshooting & Known Limitations

This guide applies to the published **[Paragon OS `v0.4.5` (AMD64 Developer Preview)](https://github.com/SEASONINREVERSES/paragon-os/releases/tag/v0.4.5)** VM bundle and notes unreleased M46 display diagnostics separately.

## Common Launch & Boot Issues

### `QEMU binary not found: qemu-system-x86_64`
Install QEMU for `x86_64` on your host:
- Debian / Ubuntu: `sudo apt install qemu-system-x86`
- Fedora: `sudo dnf install qemu-system-x86`
- Arch Linux: `sudo pacman -S qemu-system-x86`
- Or pass a custom path: `./launch-apex-os.sh --qemu /path/to/qemu-system-x86_64`

### `Refusing to use the pristine disk template as the writable working disk`
`launch-apex-os.sh` protects `apex-os-v0.4.5-disk-template.img` from writes. Pass a separate path (e.g. `--work-disk ~/apex-work.img`) or omit `--work-disk` to use the default `apex-os-work.img`.

### Backing up & resetting an existing working disk (`Refusing to overwrite existing working disk without --force`)
To prevent accidental loss of saved files in `C:\M28\`, always **identify your target disk and back it up before resetting**:
1. Confirm which working disk path will be replaced (`./launch-apex-os.sh --dry-run`; default is `./apex-os-work.img`).
2. Back up the existing working disk first if you need to retain saved files:
   ```bash
   cp -p apex-os-work.img apex-os-work.img.bak
   ```
3. Only after backing up, pass **both** `--reset-disk` and `--force`:
   ```bash
   ./launch-apex-os.sh --reset-disk --force
   ```

### No graphical display window / running over SSH
- If your Linux desktop lacks GTK/SDL libraries for QEMU, try `./launch-apex-os.sh --display sdl` or `--display gtk`.
- On a headless server or SSH session, run `./launch-apex-os.sh --headless`. Paragon OS detects that no graphical framebuffer is present, prints `[RELEASE64] VIDEO_FALLBACK=headless`, skips the splash and desktop cleanly, and drops straight into the `apex64-krnl>` serial console.

### Boot logs `[RELEASE64] MISSING path=\APEX\...`
On every release and diagnostic boot, the kernel verifies read-only that all 10 required runtime files exist on the FAT32 working disk (`SYSTEM.HIV`, `KERNEL32.DLL`, `MSVCRT.DLL`, `USER32.DLL`, `GDI32.DLL`, `EXTM28.EXE`, `MD2HTML.EXE`, `MINIGZIP.EXE`, `XXD.EXE`, `M27DOC.MD`). If a file is missing or deleted:
1. Check you extracted the entire bundle and ran `sha256sum -c SHA256SUMS`.
2. Identify the attached working disk (`./launch-apex-os.sh --dry-run`) and back it up (`cp -p apex-os-work.img apex-os-work.img.bak`) if it contains files you want to keep.
3. Recreate a clean working disk with `./launch-apex-os.sh --reset-disk --force` *(discards saved files in the old working disk)*.

### Saved files do not appear after restart
- Confirm you clicked **Save C:\M28** inside **APEX DOC STUDIO** and saw the emerald-saved status swatch before closing the app.
- Exit the desktop cleanly (**APEX → Exit to Serial**, then `shutdown`) rather than abruptly killing QEMU mid-write.
- Confirm `launch-apex-os.sh` printed `Reusing existing working disk (not overwritten)` on the second boot and pointed at the same `apex-os-work.img` path.

### VNC / Android AVNC pointer drift (two cursors)
Paragon OS uses a relative PS/2 mouse (`IRQ12`) and does not include a USB HID driver for QEMU's `-device usb-tablet`. When connecting over VNC (such as AVNC on Android), absolute touch mode can drift out of sync with the guest arrow, showing both the VNC client's local cursor and Paragon OS's smaller inner cursor.
- Switch your VNC client's input mode to **Touchpad** (relative movement) and follow the smaller Paragon OS cursor (hide the client's local cursor if supported).
- Inside Control Panel, keyboard shortcuts **`1`–`5`** switch tabs (`5` = **About Paragon**) and **`Esc`** returns to the desktop.

### Capturing serial logs for bug reports
Pass `--serial-log apex-serial.log` to `launch-apex-os.sh` (or redirect terminal output), and press **`d`** at the 3-second GRUB2 menu to inspect the system via `version`, `release-check`, `clock`, `ls`, `mem`, and `disk`.

### Unreleased M46 display & fallback diagnostics (open PR #2 / `m46-virtio-gpu-2d` only)
*Not present in published `v0.4.5` (which uses BGA `-vga std` only).* On the unreleased M46 branch:
- Check COM1 serial for `[VIDEO64] backend=virtio-gpu-2d mode=800x600x32 ...` vs. `[VIDEO64] backend=bga fallback_reason=no_device` or `fallback_reason=init_failed`.
- Kernel command-line options `apex_virtio_gpu=off` (skip virtio-gpu probe) and `apex_virtio_gpu=fail` (force controlled init failure + BGA fallback) are available for diagnostic testing.
- No 3D acceleration, dynamic mode resize, or physical-GPU display support is qualified.

### Building from source fails with grouped-target error (post-M45 `main`)
Post-M45 `Makefile` uses grouped multi-output targets (`&:`) requiring **GNU Make `4.3+`**. Upgrade `make` (Ubuntu 22.04+ or Termux `pkg upgrade make`).

## Known Limitations & Unsupported Behavior (`v0.4.5`)

- **VM-only developer preview:** Qualified only in QEMU (`-machine pc -cpu qemu64 -m 256M -vga std`, IDE ATA PIO). Not intended for bare-metal PC installation or physical GPUs.
- **ISO preview vs. disposable VM disk installation:** The default bundle runs in non-destructive ISO preview mode with a `16 MiB` writable strict-8.3 **FAT32** working disk. The `ext2`-only graphical installer and ISO-detached GNU GRUB `2.14` boot are qualified in CI on disposable VM disk images only; `exFAT` is shelved indefinitely and removed (`exfat=SHELVED_REMOVED`).
- **No user accounts or authentication:** Paragon OS runs as a single-user local live session. Password authentication and persistent user profiles are not implemented in `v0.4.5`.
- **Session-only visual preferences:** Theme and wallpaper changes in Control Panel apply only to the current boot session and are not persisted back into `SYSTEM.HIV`.
- **Built-in `(Demo)` / `*` desktop apps:** The in-kernel Explorer, offline HTML viewer, PC speaker audio demo, Notepad, Calculator, Paint, and Games are lightweight static/in-memory demos — only **APEX DOC STUDIO** (`\APEX\EXTM28.EXE`) and the bundled `MD2HTML.EXE`, `MINIGZIP.EXE`, `XXD.EXE` utilities represent the qualified external PE32+ workflow.
- **Isolated-peer UDP QEMU RTL8139 networking only (no live Internet):** `v0.4.5` qualifies QEMU RTL8139 (`0x10EC:0x8139`, `WRAP=0` 8 KiB RX ring) for **isolated-peer UDP** in CI only. Ring 3 Winsock TCP/DNS/DHCP, hardware `e1000`, on-wire DHCPv4/DNS, and live Internet access are **not** qualified.
- **Playback-only Intel ICH AC'97 audio:** `v0.4.5` qualifies QEMU Intel ICH AC'97 (`0x8086:0x2415`) 48 kHz stereo `S16_LE` playback only; audio capture / full-duplex audio is deferred.
- **FAT32 8.3 filenames only:** Long filenames (LFN) are not supported by the `v0.4.5` / M45 FAT32 driver (planned for M47).
- **No PE32 (32-bit Windows) execution on AMD64:** Only 64-bit PE32+ images run on AMD64 in `v0.4.5` (see `docs/PE32_ON_AMD64_COMPATIBILITY_PLAN.md`).
- **No upstream Qt or Wine runtime shipped:** Internal C11 prototypes (`wine_dll_m38.c`, frozen `qt_widgets_m39.c`) are not upstream Wine or Qt libraries; genuine upstream Wine/Qt compatibility is deferred to `v0.5.0` (M48–M49).
- **Windows launcher untested in CI:** `launch-apex-os.bat` is included for convenience; Linux `x86_64` (`launch-apex-os.sh`) is the CI-qualified host environment.
- **Standalone i386 deprecated:** `ARCH=i386` is frozen at `i386-freeze-v0.2.38c` (`42b154e`). Only AMD64 receives active runtime development.
