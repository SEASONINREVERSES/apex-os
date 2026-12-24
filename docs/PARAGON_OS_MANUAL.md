# Paragon OS — Operating & Developer Manual (`v0.5.3`)

**Applies to:** Paragon OS **`v0.5.3`** (`AMD64` / `x86_64`)  
**Repository:** [`SEASONINREVERSES/paragon-os`](https://github.com/SEASONINREVERSES/paragon-os)  
**Maintenance Policy:** Living document — updated alongside every milestone and release.

---

## 1. System Requirements

Paragon OS `v0.5.3` is qualified for **QEMU (`qemu-system-x86_64`)** on both Legacy BIOS (`-machine pc`) and 64-bit UEFI OVMF (`-machine q35`). Because the driver stack targets QEMU-emulated hardware (PCI `virtio-gpu` 2D / UEFI GOP / BGA, SATA/AHCI 1.3.1, NVMe 1.4, VirtIO-SCSI 1.0+, IDE ATA/ATAPI, PCI xHCI, Realtek RTL8139, and Intel ICH AC'97), **projected bare-metal requirements** (for future physical GPU and broader NIC/audio drivers) are established first below and used directly to size the **current QEMU VM specifications**.

### 1.1 Projected Bare-Metal Requirements (Post-Driver-Expansion Baseline)

Based on the AMD64 Long Mode kernel (`< 8 MiB` ELF, `2 MiB` non-paged kernel pool, `2.5 GiB` Ring 3 rebase VA arena, `256 KiB` Ring 3 stacks, `O(1)`-pool streaming PE64 loader for `>= 34 MiB` binaries), double-buffered 32-bpp framebuffer (`~7.4 MiB` at `1280x720x32`), and the `512 MiB` integrated Qt `5.15.2` + Wine `10.0` + Tier 2 runtime:

| Resource | Bare-Metal Minimum (Projected) | Bare-Metal Recommended (Projected) | Engineering Basis |
| :--- | :--- | :--- | :--- |
| **CPU** | 64-bit `x86_64` (AMD64 / Intel 64) with Long Mode, `NX`/`XD` (`EFER.NXE`), `SSE2`, `FXSAVE`/`FXRSTOR`, `RDTSC` | Multi-core `x86_64` (`>= 2.0 GHz`) with `RDRAND` (hardware entropy seeding for ChaCha20 CSPRNG) | Kernel enforces `EFER.NXE` strict W^X and `FXSAVE`/`FXRSTOR`; `csprng64.c` mixes `RDRAND` when CPUID leaf 1 ECX bit 30 is present. |
| **RAM** | **256 MiB** | **1 GiB – 4 GiB** (`4 GiB` early direct physical map active since `M60`) | Core kernel + desktop + Win32 apps run comfortably in 256 MiB; Qt `5.15.2` (`Qt5Core`/`Gui`/`Widgets`), browser workloads, and multi-DLL Windows PE64 apps benefit from 1 GiB+. |
| **Storage** | **1 GiB** local disk (`512 MiB` minimum image + free space for `ext2` root / FAT32 data) | **4 GiB – 16 GiB** SSD/HDD (SATA/AHCI, NVMe 1.4, or VirtIO-SCSI) | Integrated `512 MiB` FAT32 runtime leaves `> 450 MiB` free; `apex_blk` supports AHCI, NVMe, VirtIO-SCSI, ATA/ATAPI, USB MSC, and MBR/GPT (`DISKPART.EXE`). |
| **Graphics** | VESA VBE / UEFI GOP / linear 32-bpp framebuffer (`800x600x32`) | UEFI GOP or PCI `virtio-gpu` 2D at `1280x720x32` | Current compositor supports `virtio-gpu` 2D, UEFI GOP, and BGA at `800x600`, `1024x768`, and `1280x720` (32-bpp, 2D-only in `v0.5.3`). |
| **Firmware** | Legacy BIOS (Multiboot v1 + GRUB `2.14` `i386-pc`) | Legacy BIOS or 64-bit UEFI (hybrid Multiboot2 + GRUB `2.14` `x86_64-efi`, GPT/ESP) | Dual Legacy BIOS MBR + 64-bit UEFI OVMF GPT/ESP boot is live and CI-qualified on AHCI & NVMe. |
| **Input & USB** | PS/2 keyboard & mouse, or USB xHCI 1.1 controller + boot-protocol HID keyboard/mouse | USB xHCI 1.1+ with HID keyboard/mouse and USB Mass Storage (FAT32 LFN / `ext2`) | Both PS/2 and PCI xHCI (`0x0C:0x03:0x30`) HID + BOT/SCSI MSC are implemented. |
| **Optical / Install Media** | ATAPI CD/DVD-ROM (ISO9660) or bootable USB | ATAPI / SATA optical drive or USB flash install media | ATAPI PIO (`0x170`/`0x1F0`) + read-only ISO9660 (`D:\`) is live via `scsi_core.c`. |
| **Networking** | Realtek RTL8139 PCI (`0x10EC:0x8139`) Ethernet | Gigabit PCIe Ethernet / `virtio-net` (future milestones) with DHCPv4 + DNS | Persistent TCP/IPv4, DHCPv4, ARP, DNS, and `WS2_32.DLL` currently run over RTL8139. |
| **Audio** | Optional (Intel ICH AC'97 compatible, 48 kHz stereo `S16_LE` playback) | AC'97 / Intel HDA (future milestones) | Playback-only AC'97 (`0x8086:0x2415`) is currently qualified. |

### 1.2 Current QEMU VM Specifications (`v0.5.3` — Derived from Bare-Metal Baseline)

Use these settings when running Paragon OS `v0.5.3` in `qemu-system-x86_64` (Legacy BIOS `-machine pc` or 64-bit UEFI OVMF `-machine q35`):

| Parameter | QEMU Minimum | QEMU Recommended | Exact QEMU Flag(s) |
| :--- | :--- | :--- | :--- |
| **Machine & CPU** | `pc` (i440FX) or `q35`, `qemu64` (1 vCPU) | `q35` + OVMF (UEFI) or `pc` (BIOS), `qemu64,+rdrand` (or `-cpu host` with KVM on x86_64 Linux) | `-machine pc -cpu qemu64` or `-machine q35 -cpu qemu64` |
| **Guest RAM** | **256 MiB** | **512 MiB – 1024 MiB** | `-m 512` (minimum `-m 256`) |
| **Primary Disk (`C:\`)** | `512 MiB` raw FAT32 image on IDE Primary Master | `512 MiB`–`2 GiB` raw disk on IDE Primary Master (`index=0`) | `-drive file=apex_disk64.img,format=raw,if=ide,index=0,media=disk` |
| **CD-ROM (`D:\`)** | Bootable Paragon OS ISO on IDE Secondary Master (`index=2`) | Same (read-only ISO9660) | `-drive file=apex-os.iso,media=cdrom,if=ide,index=2,readonly=on` |
| **Display** | Standard VGA / BGA `800x600x32` | BGA or PCI `virtio-gpu` 2D at `1024x768` or `1280x720` | `-vga std` **or** `-vga none -device virtio-gpu-pci` |
| **Networking** | Optional | User-mode SLIRP + RTL8139 NIC | `-netdev user,id=net0 -device rtl8139,netdev=net0` |
| **USB (HID + Storage)** | Optional (PS/2 works by default) | PCI `qemu-xhci` + USB HID + USB Mass Storage | `-device qemu-xhci -device usb-kbd -device usb-mouse` |
| **Audio** | Optional | Intel ICH AC'97 playback | `-device AC97` |
| **Serial Console** | Recommended for diagnostics | Attached to terminal or log file | `-serial stdio` (or `-serial file:apex-serial.log`) |

---

## 2. Boot-Up, Desktop & Storage Layout

### 2.1 Boot Modes (GRUB `2.14` Kernel Command Line)
Paragon OS supports **Dual Legacy BIOS (Multiboot v1) and 64-bit UEFI (Multiboot2 + GOP + ACPI RSDP)** boot from a single hybrid ISO via GNU GRUB `2.14`, into one of two modes:
- **Release Desktop Mode (Default):** Boots directly into the 32-bpp double-buffered GUI desktop (`APEX DOC STUDIO`, CMOS RTC clock, right-click context menu, taskbar/window chrome).
- **Diagnostic Shell Mode (`apex_mode=diag`):** Drops to the interactive serial/console kernel diagnostic shell (`apex64-krnl>`), ideal for running `CMD.EXE`, testing PE64 binaries (`run-pe`), inspecting hardware (`pci`, `usb-info`, `cd-info`, `net-info`), or launching `gui-release` / `inst-gui` on demand.

### 2.2 Display Modes (`800x600`, `1024x768`, `1280x720`)
Both the Bochs Graphics Adapter (BGA, `-vga std`) and modern PCI `virtio-gpu` 2D (`-vga none -device virtio-gpu-pci`) support three 32-bpp resolutions:
- **At Boot (GRUB cmdline):** Append `apex_res=1024x768` or `apex_res=1280x720` (default: `800x600`).
- **From Kernel Shell (`apex64-krnl>`):**
  ```text
  display-mode 1024 768
  display-mode 1280 720
  display-mode 800 600
  ```
- **From Ring 3 `CMD.EXE`:**
  ```bat
  APEXCTL DISPLAY 1024 768
  APEXCTL DISPLAY 1280 720
  ```
- **Automatic Video Backend Priority:** `VirtIO-GPU 2D` -> `UEFI GOP Linear Framebuffer` (when booted under 64-bit UEFI Multiboot2) -> `Bochs BGA LFB` (`-vga std`). Note that UEFI GOP operates at the firmware-configured resolution; runtime `display-mode` switching is supported on `VirtIO-GPU 2D` and `BGA`.
- **Inspecting Firmware & Display Backend:** Run `boot-info` in `apex64-krnl>` to print `[BOOT_INFO] protocol=multiboot1|multiboot2 firmware=bios|uefi fb=gop|virtio|bga res=WxH acpi_rev=N oem=...`.

### 2.3 Drive Letters & Directory Layout
- **`C:\` (Primary Master IDE — Writable FAT32 with Full VFAT LFN):**
  - `\APEX\` — Core runtime (11 locked DLLs: `KERNEL32.DLL`, `MSVCRT.DLL`, `USER32.DLL`, `GDI32.DLL`, `SHELL32.DLL`, `WS2_32.DLL`, `IPHLPAPI.DLL`, `BCRYPT.DLL`, `CRYPT32.DLL`, `NTDLL.DLL`, `ADVAPI32.DLL`), Ring 3 shell & apps (`WINLOGON.EXE`, `PRGNDESK.EXE`, `CMD.EXE`, `DISKPART.EXE`, `APEXEXP.EXE`, `APEXTMGR.EXE`, `APEXWEB.EXE`, `EXTM28.EXE`), `SYSTEM.HIV`, `FONTS.PAK`, `ICONS.PAK`, and upstream tools (`XXD.EXE`, `MINIGZIP.EXE`, `MD2HTML.EXE`).
  - `\APEX\QT5\` — Integrated ICU-free Qt `5.15.2` (`Qt5Core.dll`, `Qt5Gui.dll`, `Qt5Widgets.dll`, `platforms\qwindows.dll`), Wine `10.0` (`SHLWAPI.DLL`, `VERSION.DLL`), `15` MIT Tier 2 DLLs, MinGW runtime DLLs, and `WO8QT.EXE`.
  - `\APEX\BROWSER\` — `APEXWEB.EXE` HTML cache (`Apex_Web_Cache.html`) and reserved `\APEX\BROWSER\UXP\` staging directory.
- **`D:\` (ATAPI CD-ROM — Read-Only ISO9660):**
  - Auto-mounted at boot if an ATAPI CD-ROM is detected on Secondary Master (`0x170`/`0xA0`), Secondary Slave (`0x170`/`0xB0`), or Primary Slave (`0x1F0`/`0xB0`).
  - Accessible transparently from both the kernel shell (`cd-info`, `cd-ls`, `cd-cat`) and Ring 3 Win32 APIs (`CreateFileA`, `ReadFile`, `FindFirstFileA`/`FindNextFileA`, `GetFileAttributesA`).
  - Strictly read-only: any write, delete, rename, or `MKDIR` targeting `D:\` returns `STATUS_ACCESS_DENIED` (`ERROR_ACCESS_DENIED`).
- **USB Mass Storage (PCI xHCI):**
  - Supports Bulk-Only Transport (`BOT`/SCSI) USB disks formatted as FAT32 (with LFN) or `ext2`, verifiable via `usb-info`, `usb-test-fat32`, and `usb-test-ext2`.
- **Win32 Clipboard:**
  - Kernel-backed clipboard (`OpenClipboard`, `EmptyClipboard`, `SetClipboardData`, `GetClipboardData`, `IsClipboardFormatAvailable`, `EnumClipboardFormats`, `CloseClipboard`) supporting `CF_TEXT` (1), `CF_UNICODETEXT` (13), and custom formats up to `64 KiB` per slot, with automatic ANSI ↔ UTF-16 synthesis.

---

## 3. File Manager (`APEXEXP.EXE`)

Paragon OS ships a native Ring 3 Win32 PE64 File Explorer (`\APEX\APEXEXP.EXE`) backed by `SHELL32.DLL` (`ShellExecuteExW`, `SHGetFolderPathW`, `CommandLineToArgvW`, `SHFileOperationW`) and writable VFAT LFN.

### Launching File Explorer
- **From `CMD.EXE`:**
  ```bat
  START \APEX\APEXEXP.EXE
  ```
- **From Kernel Diagnostic Shell (`apex64-krnl>`):**
  ```text
  run-pe \APEX\APEXEXP.EXE
  ```

### Core Capabilities
- **Directory Browsing (LFN + Optical):** Enumerates long-filename directories on `C:\` (preserving case and spaces via VFAT `0x0F` entries) and read-only ISO9660 directories on `D:\` (automatically stripping ISO9660 `;1` version suffixes).
- **File & Folder Operations:** Supports creating directories (`CreateDirectoryA`), creating/copying files (`CopyFileA`), renaming/moving (`MoveFileA`), and orphan-free LFN deletion (`DeleteFileA` / `RemoveDirectoryA`) — all verified clean under `fsck.fat -n`.
- **Clipboard Integration:** Copies selected file paths into the Win32 Clipboard (`CF_TEXT` / `CF_UNICODETEXT`) for pasting into other Win32 apps.
- **Application Launching:** Launches target PE64 executables directly via `SHELL32.DLL!ShellExecuteExW` (backed by kernel syscall `SYSCALL64_SHELL_EXEC`, `0x2023`).

---

## 4. Task Manager (`APEXTMGR.EXE`)

Paragon OS ships a native Ring 3 Win32 PE64 Task Manager (`\APEX\APEXTMGR.EXE`) backed by immutable kernel telemetry snapshots (`APEX_SYSMON_SNAPSHOT` and `APEX_PROC_ENTRY[]` via SSDT Table 2 syscalls `0x2020..0x2022`).

### Launching Task Manager
- **From `CMD.EXE`:**
  ```bat
  START \APEX\APEXTMGR.EXE
  ```
- **From Kernel Diagnostic Shell (`apex64-krnl>`):**
  ```text
  run-pe \APEX\APEXTMGR.EXE
  ```

### Telemetry & Process Control
- **Process Table (`0x2021`):** Displays each active process's **PID**, **PPID**, **Image Name**, **State**, **Thread Count**, **Working Set (KiB)**, **CPU Ticks**, and **Protected** status.
- **System Performance Snapshot (`0x2020`):** Reports live uptime ticks, CPU ticks, non-paged kernel pool (`total` / `used` / `free` out of `2 MiB`), active/total PFN page frames, and process/thread counts.
- **Safe Process Termination (`0x2022`):** Terminates non-protected user-mode Ring 3 processes by PID and reclaims all pages, handles, and pool allocations (zero-leak teardown). Protected kernel pseudo-processes (**PID 0 Idle** and **PID 4 System**) are strictly guarded and return `STATUS_ACCESS_DENIED`.
- **CLI Equivalents:** You can inspect the same kernel telemetry without the GUI using `TASKLIST`, `TASKKILL /PID <n>`, and `APEXCTL SYSMON` inside `CMD.EXE`, or `sysmon` / `mem` / `threads` in `apex64-krnl>`.

---

## 5. Command Line (`CMD.EXE` & Kernel Diagnostic Shell)

Paragon OS provides two command-line environments:
1. **Ring 3 `CMD.EXE` (`\APEX\CMD.EXE`)** — Windows-familiar CP/M–DOS command processor, `.bat`/`.cmd` script interpreter, and NT administrative CLI tools.
2. **Kernel Diagnostic Shell (`apex64-krnl>`)** — Low-level Ring 0 hardware, driver, boot, and test console (entered via GRUB `apex_mode=diag`).

### 5.1 Ring 3 `CMD.EXE` Built-in Commands

| Category | Command | Usage & Behavior |
| :--- | :--- | :--- |
| **Navigation & Listing** | `DIR` | `DIR [path]` — Lists files and subdirectories on `C:\` (with VFAT LFN) or `D:\` (ISO9660). |
| | `CD` / `CHDIR` | `CD [dir]` — Displays or changes the current working directory (supports `..` and `C:\` / `D:\` normalization). |
| **File & Directory Ops** | `MD` / `MKDIR` | `MD <dir>` — Creates a directory (supports long filenames on `C:\`; denied on read-only `D:\`). |
| | `RD` / `RMDIR` | `RD <dir>` — Removes an empty directory. |
| | `COPY` | `COPY <src> <dst>` — Copies a file (including from `D:\` CD-ROM to `C:\`). |
| | `MOVE` | `MOVE <src> <dst>` — Moves or renames a file. |
| | `REN` / `RENAME` | `REN <old> <new>` — Renames a file or directory. |
| | `DEL` / `ERASE` | `DEL <file>` — Deletes a file (orphan-free LFN cleanup). |
| | `TYPE` | `TYPE <file>` — Prints a text file's contents to stdout (works on both `C:\` and `D:\`). |
| **Environment & Shell** | `ECHO` | `ECHO [text | ON | OFF]` — Prints text or toggles batch command echo. |
| | `SET` | `SET [VAR=VALUE]` — Lists environment variables or sets/clears a variable (`%VAR%` expansion supported). |
| | `PATH` | `PATH [dirs]` — Displays or updates the executable search `PATH`. |
| | `CLS` | Clears the console screen (ANSI escape). |
| | `VER` | Prints `Paragon OS [Version 0.5.3 / NT 10.0.19045 AMD64]`. |
| | `START` | `START <exe> [args...]` — Launches a Ring 3 PE64 executable via `SHELL32.DLL!ShellExecuteExW`. |
| | `HELP` | Prints the built-in command summary. |
| | `EXIT` | `EXIT [code]` — Exits `CMD.EXE` with optional exit code. |
| **NT Admin Utilities** | `TASKLIST` | Lists active processes (Image Name, PID, Mem Usage) via SSDT `0x2021`. |
| | `TASKKILL` | `TASKKILL /PID <n>` — Terminates a user process by PID via SSDT `0x2022` (PID 0/4 protected). |
| | `IPCONFIG` | Displays live IPv4 address, subnet mask, gateway, and DNS server via `IPHLPAPI.DLL`. |
| | `APEXCTL` | `APEXCTL SYSMON` (pool/PFN/uptime), `APEXCTL CSPRNG` (ChaCha20 entropy stats), or `APEXCTL DISPLAY <w> <h>` (runtime resolution switch). |

### 5.2 Redirection, Variables & `.bat` Scripting in `CMD.EXE`
- **Output Redirection:**
  - `DIR \APEX > \APEX\LIST.TXT` (create/overwrite)
  - `ECHO Done >> \APEX\LIST.TXT` (append)
- **Variables:** `%VAR%` expands any variable set with `SET`, plus `%ERRORLEVEL%` and batch positional arguments `%1`..`%9`.
- **Batch Scripts (`.bat` / `.cmd`):** Supports `@ECHO OFF`, `REM` / `::` comments, `:LABEL`, `GOTO <label>`, `IF EXIST <path> <cmd>`, `IF <a == b> <cmd>`, `IF NOT ...`, and `CALL <script.bat> [args...]`.

### 5.3 Kernel Diagnostic Shell (`apex64-krnl>`) Quick Reference
Boot with `apex_mode=diag` (or launch from headless QEMU) to access:
- **System & Memory:** `help`, `version`, `clock`, `mem`, `mm-stats`, `pool-tags`, `exec-stats`, `locks`, `m66-selftest`, `win32k-stats`, `m67-selftest`, `winlogon-stats`, `m68-selftest`, `sysmon`, `threads`, `kpcr`, `ob`, `io`, `scm`, `eventlog`, `csprng`, `pci`
- **Storage & Optical:** `disk`, `ls`, `reg`, `lfn-test`, `cd-info`, `cd-ls [path]`, `cd-cat <path>`
- **USB (xHCI):** `usb-info`, `usb-test-fat32`, `usb-test-ext2`
- **Networking:** `net-dhcp`, `net-info`, `net-dns <host>`, `net`, `ping`
- **Display & GUI:** `display-mode <800 600 | 1024 768 | 1280 720>`, `gui`, `gui-release`, `inst-gui` (6-page graphical installer), `oobe`, `splash`
- **Program Execution & Power:** `cmd` (runs `\APEX\CMD.EXE`), `run-pe <path>`, `win32hello`, `reboot`, `shutdown`, `halt`

---

### Disk Partitioning & Volume Management (`DISKPART.EXE` & `apex_blk`)

Paragon OS routes all storage controllers—ATA PIO, ATAPI CD-ROM, USB xHCI Mass Storage, SATA/AHCI 1.3.1 (`-machine q35` / `ich9-ahci`), NVMe 1.4 (`-machine q35 -device nvme`), and VirtIO-SCSI 1.0+ (`-device virtio-scsi-pci`, sharing `drivers/storage/scsi_core.c` with ATAPI and USB MSC)—through the unified `apex_blk` / `apex_vol` block and volume layer. Use `ahci-info`, `nvme-info`, `vscsi-info`, and `mcfg-info` in the serial shell to inspect detected AHCI SATA ports (`ahci0..N`), NVMe namespaces (`nvme0..N`), VirtIO-SCSI targets (`vscsi0..N`), and ACPI `MCFG` / PCIe ECAM / MSI-X core-affinity settings.

- **Kernel serial diagnostic commands:**
  - `disk-list` — lists all registered block devices (`ata0`, `ahci0`, `nvme0`, `vscsi0`, `atapi0`, `usb0`), bus type, sector size, capacity, and partition table scheme (`RAW`, `MBR`, `GPT`, `ISO9660`).
  - `ahci-info` / `nvme-info` / `vscsi-info` / `mcfg-info` — dumps controller BARs, PCIe ECAM/MCFG segments, MSI-X core affinity, and enumerated targets.
- **UEFI OVMF GPT/ESP ISO-Detached Boot (`-machine q35`):**
  - GPT disks partitioned and formatted inside Paragon OS via `DISKPART.EXE` (FAT32 EFI System Partition + ext2 Root + BIOS Boot) cold-boot directly under 64-bit UEFI OVMF with no ISO/CD-ROM attached on both SATA/AHCI (`ich9-ahci`) and NVMe (`-device nvme`), verified by `tools/m64_uefi_install/run_m64_uefi_gpt_qual.py`.
  - `part-list <disk_id>` — inspects MBR or UEFI GPT partitions (with CRC32 verification) on `<disk_id>`.
  - `vol-list` — rescans and lists detected volumes and drive letters (`C:`, `D:`, `E:`, ...).
- **Ring 3 `DISKPART.EXE` (`C:\APEX\DISKPART.EXE`):**
  - Supports `LIST DISK`, `SELECT DISK <n>`, `LIST PARTITION`, `LIST VOLUME`, `CLEAN`, `CONVERT MBR`, `CONVERT GPT`, `CREATE PARTITION PRIMARY [SIZE=<mb>] [TYPE=FAT32|EXT2]`, `CREATE PARTITION EFI [SIZE=<mb>]`, `CREATE PARTITION BIOS [SIZE=<mb>]`, `DELETE PARTITION <n>`, `ACTIVE`, `FORMAT FS=FAT32|EXT2 [LABEL=<name>]`, `RESCAN`, and `EXIT`.
  - Executes cleanly via SSDT Table 2 storage syscalls (`0x2030`–`0x2039`); GPT tables pass `sgdisk --verify`, FAT32 partitions pass `fsck.fat -n -v`, and ext2 partitions pass `e2fsck -fn`.

### Memory Management Diagnostics (`mm-stats` & `pool-tags`, M65+)

Paragon OS tracks per-process virtual address ranges in a kernel Virtual Address Descriptor (VAD) table with 64 KiB null-guard enforcement, strict W^X, demand-zero `VirtualAlloc` commit, guard-page thread stacks (`STATUS_STACK_OVERFLOW` on exhaustion), dynamic multi-segment `MSVCRT.DLL` and Win32 `Heap*` allocators, 4-state PFN lists (`Free`, `Zeroed`, `Active`, `Standby`), global Commit Charge vs. Commit Limit, 4-byte ASCII kernel Pool Tagging, and kernel Section objects (`CreateFileMappingA/W`, `OpenFileMappingA/W`, `MapViewOfFile` shared & `FILE_MAP_COPY` copy-on-write, `UnmapViewOfFile`).

- `mm-stats` — prints 4-state PFN page counts (`Total`, `Free`, `Zeroed`, `Active`, `Standby`, `Reclaimed`), Commit Charge vs. Commit Limit, per-process Working Set / Private Bytes, and Demand-Zero / Guard-Page / Copy-on-Write fault counters plus active VAD and Section counts.
- `pool-tags` — prints the 4-byte ASCII kernel Pool Tag table (active allocations, frees, bytes in use, and peak bytes per tag).

### Executive Concurrency, IOCP & Lock Diagnostics (`exec-stats`, `locks` & `m66-selftest`, M66+)

Paragon OS provides NT-aligned Ring 3 atomic `CRITICAL_SECTION` synchronization (`InitializeCriticalSectionAndSpinCount`), I/O Completion Ports (`CreateIoCompletionPort`, `PostQueuedCompletionStatus`, `GetQueuedCompletionStatus`, `GetQueuedCompletionStatusEx`, `OVERLAPPED.hEvent` bit-0 bypass, `GetOverlappedResult`, `CancelSynchronousIo`), RDTSC cycle accounting, variable-priority boost/decay, 1-second per-device I/O timers, WDM-style Bus PDO->FDO device lifecycle, ERESOURCE lock-hierarchy validation, opt-in Kernel Verifier (Special Pool, Force IRQL, Low Resource OOM, Disk Integrity), O(1) PE64 Export Hint-Index lookup with app-local (`.local`) DLL probing, and native WinSock2 socket handles (`SO_RCVTIMEO`/`SO_SNDTIMEO`/`SO_SNDBUF` + `ReadFile`/`WriteFile`).

- `exec-stats` — prints RDTSC cycle accounting (interrupt, DPC, and thread cycles), context switches, priority boosts/decays, IOCP packet/bypass counts, cancelled synchronous I/O count, I/O timer expirations, active WDM devices, and PE64 loader hint stats.
- `locks` — prints active kernel `ERESOURCE` lock holders, lock levels, and waiter counts for deadlock diagnosis.
- `m66-selftest` — runs the in-kernel M66 verification suite (WDM PDO->FDO lifecycle, 1s I/O timer, removable media, `KeSynchronizeExecution`, lock hierarchy, self-relative IOCTL validation, priority boost/decay, and Kernel Verifier checks).

### win32k Scaling, Input Queues & Shell Contract Diagnostics (`win32k-stats` & `m67-selftest`, M67+)

- `win32k-stats` — prints M67 Shadow GDI handle utilization (active/peak out of 1,024 slots, active DIB sections, cross-process denials, batch flushes/ops), active windows, registered shell hooks, layered ARGB composites vs. opaque fast-path blits, input queue drops vs. preserved key-up/button-up headroom events, frosted hung windows, display/device broadcasts, registry notify wakeups, current work area, and `CurrentControlSet`/`LastKnownGood` IDs.
- `m67-selftest` — runs the in-kernel M67 verification suite (512+ scalable GDI handles, cross-process handle isolation, zero-copy DIBs, GDI batching, GIQ integer line & top-left rect rasterizers, fixed-point ARGB compositing, input queue key-up headroom, hung-window frosting + `SendMessageTimeout`, `SPI_SETWORKAREA` clamping vs. fullscreen, Z-order bands, `RegisterShellHookWindow`, and `RegNotifyChangeKeyValue` + `LastKnownGood` rollback).

### Ring 3 Shell Decoupling, SEH & Out-of-Process Crash Diagnostics (`winlogon-stats` & `m68-selftest`, M68+)

- `WINLOGON.EXE` — Ring 3 session supervisor (`\APEX\WINLOGON.EXE`) enforcing crash-only respawn (clean exits `0` / `STATUS_CONTROL_C_EXIT` stop without respawn; abnormal crashes respawn up to 2x with deterministic GDI/window teardown; >=3 crashes fall back to `\APEX\CMD.EXE`) and swappable `Shell=` values with `LastKnownGood` rollback.
- `PRGNDESK.EXE` — decoupled Ring 3 desktop shell (`\APEX\PRGNDESK.EXE`) consuming M67 `USER32`/`SHELL32` contracts (`SPI_SETWORKAREA`, `SHAppBarMessage`, `RegisterShellHookWindow`, `SetLayeredWindowAttributes`) and signaling boot health to Winlogon.
- `winlogon-stats` — prints active/LKG `Shell=` paths, boot health flag, shell respawns, CMD fallbacks, clean exits, LKG rollbacks, Lucovsky 1st/2nd-chance SEH counters, out-of-process crash captures, and 128 KiB `'MDMP'` minidump readiness.
- `m68-selftest` — runs the in-kernel M68 verification suite (Winlogon crash-only respawn + 3x CMD fallback, swappable `Shell=` + LKG rollback, Lucovsky SEH filter-before-unwind + `AbnormalTermination()`, and stack-trash out-of-process crash capture + 128 KiB `'MDMP'` header).

## 6. Networking, Internet Connectivity & Web Browser (`APEXWEB.EXE`)

### 6.1 Enabling Networking in QEMU
Attach the Realtek RTL8139 PCI NIC to QEMU's user-mode SLIRP NAT backend:

```bash
-netdev user,id=net0 -device rtl8139,netdev=net0
```

In QEMU SLIRP mode:
- Guest receives a DHCPv4 lease (typically `10.0.2.15/24`).
- Default gateway is `10.0.2.2` (which also reaches services listening on your host machine's `localhost`).
- Built-in DNS resolver is `10.0.2.3`.

### 6.2 Acquiring & Verifying Connectivity
1. **Acquire DHCPv4 Lease (Kernel Shell):**
   ```text
   apex64-krnl> net-dhcp
   apex64-krnl> net-info
   apex64-krnl> net-dns example.com
   ```
2. **Verify from Ring 3 `CMD.EXE`:**
   ```bat
   IPCONFIG
   ```
3. **WinSock2 Application Support:** Ring 3 PE64 binaries link against `\APEX\WS2_32.DLL` (`WSAStartup`, `socket`, `connect`, `send`, `recv`, `sendto`, `recvfrom`, `select`, `getaddrinfo`, `gethostbyname`, `closesocket`, `WSACleanup`) and `\APEX\IPHLPAPI.DLL` (`GetAdaptersInfo`, `GetNetworkParams`, `GetBestInterface`), backed by persistent kernel syscalls `0x2000..0x200A`.

### 6.3 Using `APEXWEB.EXE` (Stepping-Stone HTTP/1.1 Browser)
`\APEX\APEXWEB.EXE` exercises live TCP HTTP/1.1 fetches over `WS2_32.DLL`, HTML `<title>` / `<a href="...">` / text parsing, writable VFAT LFN caching (`\APEX\BROWSER\Apex_Web_Cache.html`), `BCRYPT.DLL` FIPS 180-4 SHA-256 cache verification, and `USER32.DLL` Clipboard URL copying.
- Run from `CMD.EXE` (`START \APEX\APEXWEB.EXE`) or `apex64-krnl>` (`run-pe \APEX\APEXWEB.EXE`) after `net-dhcp`.
- To audit or stage unbranded **Firefox / UXP (`MPL-2.0`)** browser binaries for `\APEX\BROWSER\UXP\`, run on the host:
  ```bash
  python3 tools/m57_browser/stage_uxp_browser.py --self-test
  ```

---

## 7. Testing & Debugging Native Windows NT (PE32+) Binaries

Paragon OS `v0.5.3` includes the M52 **Win NT Debugging Suite**, M68 **Lucovsky SEH & Out-of-Process `'MDMP'` Crash Capture**, and the locked 11-DLL surface (`KERNEL32`, `MSVCRT`, `USER32`, `GDI32`, `SHELL32`, `WS2_32`, `IPHLPAPI`, `BCRYPT`, `CRYPT32`, `NTDLL`, `ADVAPI32`, Wine `10.0` `SHLWAPI`/`VERSION`, and `15` MIT Tier 2 DLLs). Follow this workflow to test any 64-bit Windows PE32+ `.exe` or `.dll`:

### Step 1: Pre-Flight Import Audit on the Host (`tools/apex_deps.py`)
Before booting QEMU, check whether every imported DLL and symbol is satisfied by Paragon OS:

```bash
python3 tools/apex_deps.py --repo-root . path/to/MyApp.exe
# JSON output for CI or scripting:
python3 tools/apex_deps.py --repo-root . --json path/to/MyApp.exe
```

- Exit code `0` means the full transitive import closure is satisfied.
- Exit code `1` prints exact missing DLLs, missing named/ordinal symbols, delay-load imports, and `.reloc` / `.pdata` / TLS directory status.
- **Note:** All PE64 binaries must contain a `.reloc` section (fixed-base loading without relocations is refused by the loader's rebase arena).

### Step 2: Stage the Binary onto the FAT32 Disk Image
`apex_disk64.img` is MBR-partitioned with FAT32 Partition 1 starting at LBA `2048` (`2048 * 512 = 1048576` bytes). Always pass the `@@1048576` offset to `mtools`:

```bash
# Copy a Windows PE64 binary into C:\APEX\
mcopy -i apex_disk64.img@@1048576 -o path/to/MyApp.exe ::/APEX/MyApp.exe

# Verify directory contents and filesystem health
mdir -i apex_disk64.img@@1048576 ::/APEX/
fsck.fat -n -v apex_disk64.img
```

### Step 3: Execute & Capture In-Guest Telemetry
Boot QEMU with `-serial stdio` (or `-serial file:debug.log`) and run your binary from `apex64-krnl>` (`run-pe \APEX\MyApp.exe`) or `CMD.EXE`. Watch COM1 for structured tags:

| Serial Tag | Meaning |
| :--- | :--- |
| `[DBG_LOAD] module=<NAME> base=0x<HEX> size=0x<HEX> entry=0x<HEX> pdata=0x<VA>:0x<SZ>` | Emitted for every mapped PE64 executable and DLL; gives exact runtime load addresses for symbolication and GDB. |
| `[ODS] <message>` | Live output from `KERNEL32.DLL!OutputDebugStringA` / `OutputDebugStringW`. |
| `[STUB_HIT] <DLL>!<Func>` | Emitted whenever an app calls a fallback Tier 2 stub, showing which API needs a fuller implementation. |
| `[DBG_CRASH]` + `[DBG_FRAME] #0..#7` | Emitted on contained Ring 3 exceptions (`#PF`, `#GP`, `#UD`, `#DE`): resolves `RIP` to `mod=<NAME>+0x<RVA>`, binary-searches `.pdata` (`pdata=[0x<Begin>..0x<End>]`), and walks up to 8 page-validated RBP frames without panicking the kernel. |

### Step 4: Enable `RELAY=1` API Tracing or Host GDB
- **Win32 API Call Tracing:** Rebuild the kernel/runtime with `make ARCH=amd64 RELAY=1` to log Win32 API calls on COM1.
- **Host GDB Stub:** Launch QEMU with `-s -S` (pauses CPU at reset, opens GDB server on `localhost:1234`), attach with `gdb build/amd64/apex64.elf` (`target remote :1234`), and use the `base=0x...` address from `[DBG_LOAD]` with `add-symbol-file MyApp.exe <text_va>` to debug Ring 3 code symbolically.
- **Zero-Leak Verification:** After a binary exits (or faults and is contained with `0xC0000005`), run `mem` or `sysmon` in `apex64-krnl>` to confirm non-paged pool and PFN counts return cleanly to baseline.

---

## 8. Boot-Up & QEMU Troubleshooting

### 8.1 Reference QEMU Launch Commands

**Standard Graphical Desktop (BGA, `1024x768`, SLIRP Network, CD-ROM, USB, AC'97):**
```bash
qemu-system-x86_64 \
  -machine pc -cpu qemu64 -m 512 -no-reboot \
  -vga std \
  -drive file=apex_disk64.img,format=raw,if=ide,index=0,media=disk \
  -drive file=apex-os.iso,media=cdrom,if=ide,index=2,readonly=on \
  -boot d \
  -netdev user,id=net0 -device rtl8139,netdev=net0 \
  -device qemu-xhci -device usb-kbd -device usb-mouse \
  -device AC97 \
  -serial stdio
```

**Pure PCI `virtio-gpu` 2D Display Mode:**
Replace `-vga std` with:
```bash
-vga none -device virtio-gpu-pci
```

**Headless Diagnostic Mode (Serial Console Only):**
```bash
qemu-system-x86_64 \
  -machine pc -cpu qemu64 -m 512 -no-reboot \
  -display none -vga std \
  -drive file=apex_disk64.img,format=raw,if=ide,index=0,media=disk \
  -drive file=apex-os.iso,media=cdrom,if=ide,index=2,readonly=on \
  -boot d -serial stdio
```

### 8.2 Common Issues & Fixes

| Symptom | Cause | Fix |
| :--- | :--- | :--- |
| **`mtools` fails with `init :: non DOS media`** | `apex_disk64.img` is MBR-partitioned; FAT32 starts at LBA 2048 (`1,048,576` bytes), not offset 0. | Always pass `apex_disk64.img@@1048576` to `mcopy`, `mdir`, `mmd`, and `mdel`. |
| **`D:\` CD-ROM not detected (`cd-info` shows no drive)** | ISO attached on `index=0` (Primary Master, reserved for `C:\` HDD) or using AHCI/virtio-scsi instead of IDE ATAPI. | Attach ISO on IDE Secondary Master (`if=ide,index=2,media=cdrom,readonly=on`) or Secondary Slave (`index=3`). |
| **Write/mkdir on `D:\` fails with Access Denied** | ISO9660 (`D:\`) is strictly read-only by design. | Copy files to `C:\` first (`COPY D:\FILE.TXT C:\APEX\FILE.TXT`) before modifying them. |
| **Black screen under `virtio-gpu-pci`** | Host QEMU lacks `virtio-gpu-pci` or display backend issue. | Switch to `-vga std` (BGA), or pass `apex_virtio_gpu=fail` on the GRUB kernel command line to force BGA fallback. |
| **Networking / `APEXWEB.EXE` fails to connect** | No RTL8139 NIC attached, or DHCP lease not yet acquired. | Ensure `-netdev user,id=net0 -device rtl8139,netdev=net0` is present and run `net-dhcp` in `apex64-krnl>` (then verify with `net-info` or `IPCONFIG`). |
| **PE64 binary fails to load immediately** | Missing DLL/symbol import, missing `.reloc` section, or 32-bit PE32 binary. | Run `python3 tools/apex_deps.py --repo-root . <app.exe>`. Note that 32-bit PE32 binaries are not supported on AMD64 (`v0.5.3` is PE32+ x64 only). |
| **`Makefile` errors out with GNU Make version error** | Grouped multi-output targets (`&:`) require **GNU Make `4.3+`**. | Upgrade `make` (`sudo apt-get install make` on Ubuntu 22.04+ / Debian 12+ x86_64). |
| **Disk image corrupted after forced VM power-off** | Interrupted FAT32 write before clean `shutdown` / `reboot`. | Run `fsck.fat -n apex_disk64.img` on the host to inspect; restore from a clean backup or run `launch-apex-os.sh --reset-disk --force`. |
| **Need full boot logs for a bug report** | Default QEMU console scrolls past early boot diagnostics. | Add `-serial file:apex-serial.log` to QEMU and inspect `[DBG_LOAD]`, `[STUB_HIT]`, `[DBG_CRASH]`, `[ATAPI]`, `[ISO9660]`, and `[RELEASE64]` lines. |
