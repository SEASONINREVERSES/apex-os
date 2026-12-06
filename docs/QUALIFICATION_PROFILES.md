# Apex OS / Ape X — Qualification Profiles & Early Integration Targets (`M31.4`)

All device selections below are grounded in inspected implementation support (Apex OS `v0.4.1` and ReactOS `9425bc517909906e8299c99653e2558c618a48bd`), **not guesswork**.

## 1. Qualified Host & Sandbox Toolchains

| Environment | OS / Runner | Key Tool Versions | Capabilities |
| :--- | :--- | :--- | :--- |
| **GitHub Actions CI** | `ubuntu-latest` (`x86_64`) | `gcc`, `gcc-multilib`, `x86_64-w64-mingw32-gcc`, `ld`, `nasm`, `qemu-system-x86_64`, `grub-mkrescue` (`grub-pc-bin` + `xorriso`), `mtools`, `dosfstools` (`fsck.fat`), `e2fsprogs` (`mke2fs`/`e2fsck`), `python3` + `Pillow` + `PyYAML`, `zlib1g-dev` | Full kernel + PE32+ DLL/app builds, ISO/disk build, live QEMU multi-boot QMP & oracle qualification, 64-bit ASan+UBSan & `-m32` host tests |
| **Offline Sandbox VM** | Debian 12 (`x86_64`) | `gcc 12.2.0`, GNU `ld 2.40`, `as 2.40`, `make 4.3`, `python 3.11.2`, `bash 5.2.15`, `git 2.39.5`, `e2fsck 1.47.0`, `mke2fs 1.47.0` | Kernel `ARCH=amd64`/`ARCH=i386` compilation, 64-bit `host-check`, 64-bit ASan+UBSan `host_pe32test`/`host_ldrfuzz`, all offline `--self-test` suites (`nasm`, `mingw-w64`, `qemu`, `grub-mkrescue`, `mcopy`, `fsck.fat`, `-m32` absent locally) |

## 2. Primary Baseline VM Profile (`M31`–`M33`, active in `v0.4.1`)

| Dimension | Recorded Configuration | Evidence / Status |
| :--- | :--- | :--- |
| **Emulator** | `qemu-system-x86_64` | Active in CI (`launch-apex-os.sh`) |
| **Machine / CPU** | `-machine pc -cpu qemu64 -m 256M` (increase to `-m 512M` when profiling Qt/ext2 cache if documented) | Active (`v0.4.1` Run #94) |
| **Firmware & Boot Mode** | Legacy BIOS + GRUB2 Multiboot ISO (`boot64.S` → `apex_krnl64.elf`), modes `apex_mode=release\|diag\|test` | Active (`v0.4.1` Run #94) |
| **Primary Storage** | PIIX3 IDE primary master (`-drive file=<work.img>,format=raw,if=ide`), MBR partition 1, `16 MiB` FAT32 (`fsck.fat -n` clean) | Active (`drivers/storage/ata_pio.c` LBA28) |
| **Display Mode / Backend** | `-vga std` (Bochs Graphics Adapter / VBE LFB, `800×600×32bpp` XRGB8888 storage, double-buffered) | Active (`drivers/video/bga_fb.c`, `windows/core/win32k.c`) |
| **Input Devices** | Legacy PS/2 keyboard (`IRQ1`, Set 1 scancodes + modifiers) and relative PS/2 mouse (`IRQ12`) | Active (`drivers/input/ps2_input.c`) |
| **Serial & Exit Oracle** | `-serial file:<log>` (COM1 `0x3F8`) + `-device isa-debug-exit,iobase=0xf4,iosize=0x04` (`rc=33` pass / `rc=35` fail) | Active in CI |
| **Automation Control** | QMP Unix socket (`-qmp unix:<sock>,server,nowait`) for deterministic keyboard/mouse input & `screendump` PPMs | Active (`tools/run_m*_qmp.py`) |

## 3. Planned Hardware Expansion Profiles (`M34`–`M42`)

### 3.1 Storage Expansion Profile (`M34` ext2 & `M40` Installer)
- **Secondary / target disk:** Sparse raw IDE drive (`-drive file=<ext2.img>,format=raw,if=ide,index=1`), minimum **`6 GiB` sparse** for `M34-T04` (genuine allocated file `> 4 GiB`, requiring LBA48 + 64-bit offsets in block path).
- **Non-target protection disk (`M40-T03`):** Dedicated third raw image with known SHA-256 before/after installer run to prove zero writes outside the selected disk.
- **Independent verifier:** `e2fsck -fn` and `debugfs` (`e2fsprogs 1.47.0+`).
- **Installed boot layout plan (preliminary, frozen in `M40.0`):** MBR with Partition 1 FAT32 boot/GRUB (`>= 64 MiB`) + Partition 2 ext2 system/data volume (`>= 512 MiB` minimal install, `>= 6 GiB` for large-file test).

### 3.2 Candidate NIC Selection (`M36`)

| Candidate | QEMU Flag | ReactOS Path (`9425bc51...`) | DMA Width | Assessment |
| :--- | :--- | :--- | :--- | :--- |
| **Intel PRO/1000 MT (`82540EM`)** *(Primary)* | `-device e1000,netdev=n0` | `drivers/network/dd/e1000/` | **64-bit** (`UINT64 Address`) | **Preferred candidate:** Default QEMU x86_64 PCI NIC, active ReactOS `GPL-2.0+` C miniport, clean MMIO descriptor rings, no 32-bit physical ceiling. |
| Realtek `RTL8139` *(Secondary)* | `-device rtl8139,netdev=n0` | `drivers/network/dd/rtl8139/` | **32-bit (`< 4 GiB`)** | Embryonic Apex polling stub already exists in `net/ndis/ndis.c`, but requires strictly `< 4 GiB` DMA allocation and bounce/ring copy. |
| NE2000 PCI *(Fallback reference)* | `-device ne2k_pci,netdev=n0` | `drivers/network/dd/ne2000/` | PIO (no DMA) | Legacy fallback only; slow programmed I/O. |

- **Controlled test oracle (`M36.4`):** QEMU user-mode SLIRP (`-netdev user,id=n0,hostfwd=...`) or local loopback socket netdev paired with a controlled Python HTTP/TCP/UDP/DNS server on the CI runner host (`10.0.2.2`), never relying solely on the public internet.

### 3.3 Candidate Audio Device Selection (`M37`)

| Candidate | QEMU Flag | ReactOS Path (`9425bc51...`) | Audio Capture/Verify Backend | Assessment |
| :--- | :--- | :--- | :--- | :--- |
| **Intel ICH AC'97** *(Primary candidate, not pre-approved)* | `-device AC97,audiodev=a0` | `drivers/wdm/audio/drivers/ac97/` + `backpln/portcls/` | `-audiodev wav,id=a0,path=...` (playback verification) + headless synthetic capture backend (verify QEMU CLI support in M37.0) | Simple PCI bus-master BDL (Buffer Descriptor List) hardware supporting full duplex 16-bit stereo PCM (48 kHz). **Audit note:** ReactOS `ac97` is C++ COM/PortCls-based and needs WDK sample provenance check before deciding `adapt` vs `reference`. |

## 4. Early Integration Target Shortlists (`M38` Wine & `M39` Qt)

Identified early in M31.4 to expose runtime/loader gaps during M33 & M35:

- **M38 Wine DLL shortlist (`>= 2` DLLs, finalized in `M38.0`):**
  1. **`shlwapi.dll`** (`dll/win32/shlwapi/`, `LGPL-2.1-or-later`) — Path manipulation, string formatting, URL helpers; zero `wineserver` dependency for core functions; directly useful to Windows utilities and Qt file dialogs.
  2. **`version.dll`** (`dll/win32/version/`, `LGPL-2.1-or-later`) — PE `VS_VERSIONINFO` resource inspection (`GetFileVersionInfoSizeW`, `GetFileVersionInfoW`, `VerQueryValueW`); directly exercised by Qt/Windows apps.
  - *Avoided for initial M38 proof:* `user32.dll`, `gdi32.dll`, `ntdll.dll` (deeply coupled to `wineserver` / Unix host syscalls; remain native Apex OS per `mergedcomponents/wine_tier_manifest.inf`).
- **M39 Windows-targeted Qt Widgets application shortlist (finalized in `M35.0` / `M39.0`):**
  - **Toolkit:** Qt 5.15 LTS (MinGW-w64 `x86_64`, `LGPL-3.0-only`, dynamic DLLs `Qt5Core.dll`, `Qt5Gui.dll`, `Qt5Widgets.dll`, plus standard `platforms/qwindows.dll` software GDI raster plugin — zero OpenGL/ANGLE requirement).
  - **Application:** Minimal reproducible Qt Widgets text editor (`QMainWindow` + `QMenuBar` + `QPlainTextEdit` + `QTimer` status indicator + `QFileDialog`/Open+Save to ext2 + modal `QMessageBox`/Find dialog), built from source under MIT/BSD license in CI so M39-T01–T08 are completely deterministic.
  - **Early dependency warnings flagged for M35:** Table-driven AMD64 SEH/unwind (`.pdata`/`.xdata`), `DllMain` execution for static IAT DLLs, multi-thread TLS callbacks, Unicode (`*W` Win32 APIs), `WaitForMultipleObjects`, critical sections / SRW locks / condition variables, `GetModuleHandleExW`, `LoadLibraryExW`, `GetProcAddress`, and `CreateDIBSection` + TrueType metrics in M33.
