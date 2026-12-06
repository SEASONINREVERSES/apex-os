# Apex OS `v0.4.0` — Troubleshooting & Known Limitations

## Common Launch & Boot Issues

### `QEMU binary not found: qemu-system-x86_64`
Install QEMU for `x86_64` on your host:
- Debian / Ubuntu: `sudo apt install qemu-system-x86`
- Fedora: `sudo dnf install qemu-system-x86`
- Arch Linux: `sudo pacman -S qemu-system-x86`
- Or pass a custom path: `./launch-apex-os.sh --qemu /path/to/qemu-system-x86_64`

### `Refusing to use the pristine disk template as the writable working disk`
`launch-apex-os.sh` protects `apex-os-v0.4.0-disk-template.img` from writes. Pass a separate path (e.g. `--work-disk ~/apex-work.img`) or omit `--work-disk` to use the default `apex-os-work.img`.

### `Refusing to overwrite existing working disk without --force`
To prevent accidental loss of saved files in `C:\M28\`, `--reset-disk` requires explicit confirmation:
```bash
./launch-apex-os.sh --reset-disk --force
```

### No graphical display window / running over SSH
- If your Linux desktop lacks GTK/SDL libraries for QEMU, try `./launch-apex-os.sh --display sdl` or `--display gtk`.
- On a headless server or SSH session, run `./launch-apex-os.sh --headless`. Apex OS detects that no BGA hardware framebuffer is present, prints `[RELEASE64] VIDEO_FALLBACK=headless`, skips the splash and desktop cleanly, and drops straight into the `apex64-krnl>` serial console.

### Boot logs `[RELEASE64] MISSING path=\APEX\...`
On every release and diagnostic boot, the kernel verifies read-only that all 10 required runtime files exist on the FAT32 working disk (`SYSTEM.HIV`, `KERNEL32.DLL`, `MSVCRT.DLL`, `USER32.DLL`, `GDI32.DLL`, `EXTM28.EXE`, `MD2HTML.EXE`, `MINIGZIP.EXE`, `XXD.EXE`, `M27DOC.MD`). If a file is missing or deleted:
1. Check you extracted the entire bundle and ran `sha256sum -c SHA256SUMS`.
2. Check if you attached an older disk image or deleted a file from `apex-os-work.img`.
3. Recreate a clean working disk with `./launch-apex-os.sh --reset-disk --force` *(discards saved files in the old working disk)*.

### Saved files do not appear after restart
- Confirm you clicked **Save C:\M28** inside **APEX DOC STUDIO** and saw the emerald-saved status swatch before closing the app.
- Exit the desktop cleanly (**APEX → Exit to Serial**, then `shutdown`) rather than abruptly killing QEMU mid-write.
- Confirm `launch-apex-os.sh` printed `Reusing existing working disk (not overwritten)` on the second boot and pointed at the same `apex-os-work.img` path.

### VNC / Android AVNC pointer drift (two cursors)
Apex OS uses a relative PS/2 mouse (`IRQ12`) and does not include a USB HID driver for QEMU's `-device usb-tablet`. When connecting over VNC (such as AVNC on Android), absolute touch mode can drift out of sync with the guest arrow, showing both the VNC client's local cursor and Apex OS's smaller inner cursor.
- Switch your VNC client's input mode to **Touchpad** (relative movement) and follow the smaller Apex OS cursor (hide the client's local cursor if supported).
- Inside Control Panel, keyboard shortcuts **`1`–`5`** switch tabs (`5` = **About Apex**) and **`Esc`** returns to the desktop.

### Capturing serial logs for bug reports
Pass `--serial-log apex-serial.log` to `launch-apex-os.sh` (or redirect terminal output), and press **`d`** at the 3-second GRUB2 menu to inspect the system via `version`, `release-check`, `ls`, `mem`, and `disk`.

## Known Limitations & Unsupported Behavior (`v0.4.0`)

- **VM-only developer preview:** Qualified only in QEMU (`-machine pc -cpu qemu64 -m 256M -vga std`, IDE ATA PIO). Not intended for bare-metal PC installation.
- **No OS installer:** The `oobe` wizard and `setup` dry-run are retained development prototypes. They are bypassed and disabled in release mode (`apex_mode=release`).
- **No user accounts or authentication:** Apex OS runs as a single-user local live session. Password authentication and persistent user profiles are not implemented in `v0.4.0`.
- **Session-only visual preferences:** Theme and wallpaper changes in Control Panel apply only to the current boot session and are not persisted back into `SYSTEM.HIV`.
- **Built-in `(Demo)` / `*` desktop apps:** The in-kernel Explorer, offline HTML viewer, PC speaker audio demo, Notepad, Calculator, Paint, and Games are lightweight static/in-memory demos — only **APEX DOC STUDIO** (`\APEX\EXTM28.EXE`) and the bundled `MD2HTML.EXE`, `MINIGZIP.EXE`, `XXD.EXE` utilities represent the qualified external PE32+ workflow.
- **No live internet networking:** The NDIS adapter is a software loopback demo stub (`RTL8139` hardware DMA is not implemented).
- **FAT32 8.3 filenames only:** Long filenames (LFN) are not supported by the current FAT32 driver.
- **No PE32 (32-bit Windows) execution on AMD64:** Only 64-bit PE32+ images run on AMD64 in `v0.4.0` (see `docs/PE32_ON_AMD64_COMPATIBILITY_PLAN.md` for future plans).
- **No Qt 5 or Wine runtime bundled:** Earlier historical prototypes referenced Qt 5 / Wine staging; neither runtime ships in `v0.4.0`.
- **Windows launcher untested in CI:** `launch-apex-os.bat` is included for convenience; Linux `x86_64` (`launch-apex-os.sh`) is the CI-qualified host environment.
- **Standalone i386 deprecated:** `ARCH=i386` is frozen at `i386-freeze-v0.2.38c` (`42b154e`). Only AMD64 receives active runtime development.
