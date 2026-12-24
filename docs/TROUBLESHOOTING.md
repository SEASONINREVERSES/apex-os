# Paragon OS `v0.5.3` — Troubleshooting & Known Limitations

This guide applies to **[Paragon OS `v0.5.3` (AMD64)](https://github.com/SEASONINREVERSES/paragon-os/releases/tag/v0.5.3)**. For full QEMU reference commands and Windows PE64 debugging steps, see [`docs/PARAGON_OS_MANUAL.md`](PARAGON_OS_MANUAL.md).

## Common Launch & Boot Issues

### `QEMU binary not found: qemu-system-x86_64`
Install QEMU for `x86_64` (and OVMF for 64-bit UEFI testing) on your host:
- Debian / Ubuntu: `sudo apt install qemu-system-x86 ovmf`
- Fedora: `sudo dnf install qemu-system-x86 edk2-ovmf`
- Arch Linux: `sudo pacman -S qemu-system-x86 edk2-ovmf`
- Or pass a custom path: `./launch-apex-os.sh --qemu /path/to/qemu-system-x86_64`

### `Refusing to use the pristine disk template as the writable working disk`
`launch-apex-os.sh` protects `apex-os-v0.5.3-disk-template.img` from writes. Pass a separate path (e.g. `--work-disk ~/apex-work.img`) or omit `--work-disk` to use the default `apex-os-work.img`.

### Backing up & resetting an existing working disk (`Refusing to overwrite existing working disk without --force`)
1. Confirm which working disk path will be replaced (`./launch-apex-os.sh --dry-run`; default is `./apex-os-work.img`).
2. Back up the existing working disk first if you need to retain saved files:
   ```bash
   cp -p apex-os-work.img apex-os-work.img.bak
   ```
3. Only after backing up, pass **both** `--reset-disk` and `--force`:
   ```bash
   ./launch-apex-os.sh --reset-disk --force
   ```

### `mtools` fails with `init :: non DOS media`
`apex_disk64.img` is MBR-partitioned with FAT32 Partition 1 starting at LBA `2048` (`1,048,576` bytes), not offset `0`. Always pass `apex_disk64.img@@1048576` to `mcopy`, `mdir`, `mmd`, and `mdel`.

### No graphical display window / running over SSH
- If your Linux desktop lacks GTK/SDL libraries for QEMU, try `./launch-apex-os.sh --display sdl` or `--display gtk`.
- On a headless server or SSH session, run `./launch-apex-os.sh --headless`. Paragon OS prints `[RELEASE64] VIDEO_FALLBACK=headless` and drops cleanly into the `apex64-krnl>` serial console.

### Display backend & `virtio-gpu` 2D / UEFI GOP diagnostics
- Automatic backend priority is **`virtio-gpu` 2D -> UEFI GOP -> BGA**. Check COM1 serial or run `boot-info` in `apex64-krnl>` to see the active protocol, firmware, backend, and resolution.
- Pass `apex_virtio_gpu=off` or `apex_virtio_gpu=fail` on the GRUB command line to force BGA fallback.
- Runtime resolution switching (`display-mode 1024 768` / `1280 720` or `APEXCTL DISPLAY`) is supported on `virtio-gpu` 2D and BGA; UEFI GOP runs at the firmware-configured resolution.

### `D:\` CD-ROM not detected or write fails with Access Denied
- Attach the ISO on IDE Secondary Master (`if=ide,index=2,media=cdrom,readonly=on`) or Secondary Slave (`index=3`), not `index=0` (reserved for `C:\` HDD).
- ISO9660 (`D:\`) is strictly read-only by design; copy files to `C:\` first before modifying them.

### Networking / `APEXWEB.EXE` fails to connect
- Confirm QEMU includes `-netdev user,id=net0 -device rtl8139,netdev=net0`.
- Run `net-dhcp` in `apex64-krnl>` and verify with `net-info` or `IPCONFIG` in `CMD.EXE` (`10.0.2.15/24`, gateway `10.0.2.2`, DNS `10.0.2.3`).

### PE64 binary fails to load or faults at runtime
- Run the host pre-flight auditor first: `python3 tools/apex_deps.py --repo-root . <app.exe>`.
- All PE64 binaries must include a `.reloc` section (fixed-base loading is refused). 32-bit PE32 binaries are not supported on AMD64.
- Capture COM1 serial logs (`--serial-log apex-serial.log`) and inspect `[DBG_LOAD]`, `[ODS]`, `[STUB_HIT]`, and `[DBG_CRASH]` / `[DBG_FRAME]` traces.

### VNC pointer drift (two cursors)
With relative PS/2 mouse input (`IRQ12`), VNC clients in absolute touch mode can drift out of sync with the guest cursor. Switch the VNC client to **Touchpad (relative)** mode or attach PCI USB xHCI HID (`-device qemu-xhci -device usb-kbd -device usb-mouse`).

### Building from source fails with grouped-target error
The `Makefile` uses grouped multi-output targets (`&:`) requiring **GNU Make `4.3+`** on Linux `x86_64` (Ubuntu `22.04+` / Debian `12+`).

## Known Limitations & Unsupported Behavior (`v0.5.3`)

- **QEMU VM target:** Qualified in QEMU (`-machine pc` Legacy BIOS and `-machine q35` 64-bit UEFI OVMF). Not qualified for bare-metal PC installation or physical GPUs.
- **2D-only display backends:** `virtio-gpu` 2D, UEFI GOP, and BGA are 2D-only in `v0.5.3`. Software OpenGL (`softpipe`/`llvmpipe`, `v0.5.6+`) and x86_64 Linux+KVM `virtio-gpu-gl` 3D (`v0.6.x+`) are planned for future releases.
- **No Android / Termux / mobile host support:** Official build, CI, and future 3D/OpenGL acceleration target **Linux `x86_64`** hosts only.
- **Single-user local session:** `WINLOGON.EXE` provides Ring 3 session supervision, crash-only shell respawn, and `Shell=` switching, not multi-user password authentication or persistent user profiles.
- **Playback-only AC'97 audio:** Intel ICH AC'97 (`0x8086:0x2415`) is qualified for 48 kHz stereo `S16_LE` playback only; audio capture / full-duplex audio is deferred.
- **Supported filesystems:** Writable VFAT LFN **FAT32** (`C:\`), writable **`ext2`** bootable root, and read-only **ISO9660** (`D:\`). **`exFAT` is shelved indefinitely and removed (`exfat=SHELVED_REMOVED`).**
- **No PE32 (32-bit Windows) execution on AMD64:** Only 64-bit PE32+ images execute on AMD64 (see `docs/PE32_ON_AMD64_COMPATIBILITY_PLAN.md`).
- **Windows launcher untested in CI:** `launch-apex-os.bat` is included for convenience; Linux `x86_64` (`launch-apex-os.sh`) is the CI-qualified host environment.
- **Standalone i386 deprecated:** `ARCH=i386` is frozen at `i386-freeze-v0.2.38c` (`42b154e`). Only AMD64 receives active runtime development.
