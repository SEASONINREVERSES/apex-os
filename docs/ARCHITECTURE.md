# Paragon OS Architecture (`v0.5.3` — AMD64 NT-Oriented OS)

Paragon OS is an MIT-licensed (for original Paragon OS code; source-informed components follow repository provenance tracking and are not labeled clean-room), Windows NT-oriented 64-bit (`amd64` / `x86-64`) operating system designed and qualified for QEMU (`-machine pc` Legacy BIOS and `-machine q35` 64-bit UEFI OVMF). **AMD64 is the sole actively developed kernel target** (`Makefile`: `ARCH ?= amd64`, requiring **GNU Make `4.3+`**); the standalone i386 (`x86-32`) kernel is formally deprecated and frozen at tag `i386-freeze-v0.2.38c` (`42b154e`).

## 1. Dual Legacy BIOS & 64-Bit UEFI Boot (`M60`–`M64`)

- **Bootstrap (`base/boot/amd64/boot64.S`, `base/boot/multiboot2.c`):** Loaded by GNU GRUB `2.14` via **Multiboot v1** (`0x2BADB002`, Legacy BIOS `i386-pc`) or **Multiboot2** (`0xE85250D6`, 64-bit UEFI `x86_64-efi` with GOP framebuffer and ACPI RSDP handoff). Initializes 4-level paging (`PML4`) with a **4 GiB early direct physical map** at `0xFFFF800000000000` (`PML4[256]`) and the higher-half kernel image at `0xFFFFFFFF80000000` (`PML4[511]`). Enables `PAE`, `LME`, `NXE`, `SCE`, `WP`, and transitions to 64-bit Long Mode before calling `KiSystemStartup64`.
- **Independent ISO-Detached Installed Boot:** Supports both Legacy BIOS MBR (`i386-pc`) and **64-bit UEFI OVMF GPT/ESP** (`x86_64-efi` `\EFI\BOOT\BOOTX64.EFI` + BIOS Boot Partition) installed-disk boot via unmodified GNU GRUB `2.14` (`GPL-3.0-or-later`, SHA-256 + OpenPGP primary-key verified) onto SATA/AHCI (`ich9-ahci`) and NVMe (`-device nvme`) disks with FAT32 ESP/boot and **`ext2`** root.
- **Kernel Command-Line Modes (`base/ntos/init/main64.c`):**
  - `apex_mode=release` *(default GRUB entry `0`, hotkey `r`)*: Non-destructive boot mounting storage + `\APEX\SYSTEM.HIV`, verifying required runtime files, and launching the graphical desktop (with headless serial fallback to `apex64-krnl>`).
  - `apex_mode=diag` *(GRUB entry `1`, hotkey `d`)*: Drops directly to the `apex64-krnl>` diagnostic serial shell (`boot-info`, `mm-stats`, `pool-tags`, `exec-stats`, `locks`, `win32k-stats`, `winlogon-stats`, `disk-list`, `ahci-info`, `nvme-info`, `vscsi-info`, `mcfg-info`, `net-dhcp`, `usb-info`, `cd-info`, `cmd`, `run-pe`, `gui-release`, `inst-gui`, `shutdown`).
  - `apex_mode=test` *(GRUB entry `2`, hotkey `t`)*: Internal regression boot path used by automated CI suites.

## 2. Executive, Memory Manager & NT Fundamentals (`M65`–`M68`)

- **Memory Manager (`base/ntos/mm/amd64/vmm64.c`, `M65`):**
  - Strict **W^X** (zero `RWE` `LOAD` segments in `apex_krnl64.elf`, `756 KiB` / `elf_phys_end=0x00997544 < 8 MiB`), zero Ring 0 FP/SSE instructions, and hardware **NX** (`EFER.NXE`).
  - Per-process **Virtual Address Descriptor (VAD)** table with 64 KiB null-guard enforcement, demand-zero `VirtualAlloc` commit, guard-page thread stacks (`STATUS_STACK_OVERFLOW`), dynamic multi-segment `Heap*`/`MSVCRT` allocators, **4-state PFN** (`Free`, `Zeroed`, `Active`, `Standby`) with global Commit Charge vs. Commit Limit, kernel **Section Objects** (`CreateFileMapping`/`MapViewOfFile` shared & `FILE_MAP_COPY` COW), and 4-byte ASCII kernel **Pool Tagging** (`mm-stats`, `pool-tags`).
- **Executive Concurrency, IOCP, WDM & Verifier (`M66`):**
  - Preemptive blocking scheduler (`base/ntos/ke/amd64/sched64.c`, `ctx64.S`, `FXSAVE`/`FXRSTOR`, `TEB64`, RDTSC cycle accounting, variable-priority boost/decay).
  - Ring 3 atomic spin `CRITICAL_SECTION` (`InitializeCriticalSectionAndSpinCount`), **I/O Completion Ports** (`CreateIoCompletionPort`, `PostQueuedCompletionStatus`, `GetQueuedCompletionStatus(Ex)`, `OVERLAPPED.hEvent` bit-0 bypass, `CancelSynchronousIo`), **`ERESOURCE`** reader/writer locks with hierarchy checks (`locks`), 1-second per-device I/O timers, WDM Bus **PDO→FDO** device lifecycle, opt-in **Kernel Verifier** (Special Pool, Force IRQL, Low Resource OOM, Disk Integrity), and `O(1)` PE64 Export Hint-Index lookup with `.local` probing.
- **Fault Containment, Lucovsky SEH & Out-of-Process Crash Capture (`base/ntos/ke/amd64/arch64.c`, `m68_seh_winlogon.c`, `sys_m68.c`, `M68`):**
  - Fast `SYSCALL`/`SYSRET` ABI, **zero `KeUserModeCallback` upcalls** (`ke_cb=0`), explicit `ProbeForRead`/`ProbeForWrite`, Lucovsky 1st/2nd-chance SEH (filter-before-unwind + `AbnormalTermination()`), `.pdata`/`UNWIND_INFO` stack traces (`[DBG_CRASH]`/`[DBG_FRAME]`), and Ring 0 out-of-process crash capture emitting a 128 KiB `'MDMP'` minidump header while reclaiming all pages, handles, and pool allocations with zero leaks (`docs/WO6_LIFECYCLE_CONTRACT.md`).

## 3. User-Mode PE32+ Subsystem (`11` Locked DLLs / `782` Exports)

User-mode applications are standard 64-bit Windows PE32+ images compiled with `x86_64-w64-mingw32-gcc` (requiring `.reloc`; fixed-base loading is refused). All `11` Paragon OS PE64 DLLs are enforced append-only by **WO 5** (`0` retired ordinals, preserving all `331` `v0.4.5` core ordinals):

| DLL | Locked Exports | Key Scope |
| :--- | ---: | :--- |
| `KERNEL32.DLL` | `234` | Files/VFAT LFN, pipes, processes/threads, VAD/Heap/Sections, IOCP, sync, console I/O, `[ODS]` |
| `MSVCRT.DLL` | `238` | Buffered `stdio`, dynamic slab heap, strings, `qsort`/`bsearch`, process/CRT helpers |
| `USER32.DLL` | `172` | Window classes, per-thread input queues, controls, Win32 Clipboard, layered windows, shell contracts (zero cross-import on `GDI32.DLL`) |
| `GDI32.DLL` | `53` | 1,024-slot Shadow GDI handles, zero-copy DIBs, batching, GIQ rasterizer, ARGB compositing (strictly 2 PE sections: `.text` + `.edata`) |
| `WS2_32.DLL` | `27` | WinSock2 TCP/UDP/DNS, `select`, socket timeouts & native `ReadFile`/`WriteFile` handles |
| `ADVAPI32.DLL` | `13` | Registry access, `RegNotifyChangeKeyValue`, `LastKnownGood`, service/crypto helpers |
| `CRYPT32.DLL` | `13` | Certificate store, Base64, DPAPI envelope |
| `NTDLL.DLL` | `11` | Native NT runtime helpers, SEH/unwind, CSPRNG bridge |
| `SHELL32.DLL` | `10` | `ShellExecuteExW`, `SHAppBarMessage`, `SHGetFolderPathW`, `CommandLineToArgvW`, `SHFileOperationW` |
| `BCRYPT.DLL` | `8` | ChaCha20 CSPRNG (`RDRAND` + `RDTSC`) + FIPS 180-4 SHA-256 |
| `IPHLPAPI.DLL` | `3` | `GetAdaptersInfo`, `GetNetworkParams`, `GetBestInterface` |

- **Bundled Upstream Runtimes (`\APEX\QT5\`):** Unmodified upstream **Wine `10.0`** (`LGPL-2.1-or-later`) `SHLWAPI.DLL` & `VERSION.DLL`, upstream ICU-free **Qt `5.15.2`** (`LGPL-3.0-only`: `Qt5Core`, `Qt5Gui`, `Qt5Widgets`, `platforms\qwindows.dll`, `WO8QT.EXE`), `15` MIT Tier 2 DLLs, and MinGW runtime DLLs.
- **Ring 3 Shell & Applications (`\APEX\`):** **`WINLOGON.EXE`** (crash-only supervisor, swappable `Shell=` + LKG rollback, 3x crash `CMD.EXE` fallback), **`PRGNDESK.EXE`** (decoupled Ring 3 desktop shell), **`APEXEXP.EXE`** (File Explorer), **`APEXTMGR.EXE`** (Task Manager), **`DISKPART.EXE`** (MBR/GPT partitioner & formatter), **`CMD.EXE`** (CP/M–DOS shell & `.bat` engine), **`APEXWEB.EXE`** (HTTP/1.1 browser + UXP `MPL-2.0` staging), **`EXTM28.EXE`** (APEX DOC STUDIO), and pinned unmodified `MD2HTML.EXE`, `MINIGZIP.EXE`, `XXD.EXE`.

## 4. Storage, Networking, Audio, Display & `win32k`

- **Unified Storage (`drivers/storage/apex_blk.c`, `apex_vol.c`, `M59` & `M61`–`M64`):**
  - Uniform block/volume layer hosting **SATA/AHCI 1.3.1** (`drivers/storage/ahci.c`), **NVMe 1.4** (`drivers/storage/nvme.c` + ACPI `MCFG` / PCIe ECAM / MSI-X affinity), **VirtIO-SCSI 1.0+** (`drivers/storage/virtio_scsi.c` sharing `scsi_core.c` with ATAPI & USB MSC), **IDE ATA PIO** (`ata_pio.c`), **ATAPI CD-ROM** (`atapi.c`), and **USB xHCI Mass Storage** (`drivers/usb/xhci.c`).
  - Filesystems: `512 MiB` writable **FAT32 with full VFAT LFN** (`C:\`, `fsck.fat -n -v` clean), writable **`ext2`** bootable root (`e2fsck -fn` clean), and read-only **ISO9660** (`D:\`). **exFAT (M40) is shelved indefinitely and removed (`exfat=SHELVED_REMOVED`).**
- **Networking & Audio:**
  - **Networking (`M53`, `M66`):** Persistent QEMU RTL8139 (`0x10EC:0x8139`) TCP/IPv4 stack with DHCPv4, ARP, RFC 1035 DNS, and Ring 3 WinSock2 over QEMU SLIRP (`-netdev user`).
  - **Audio (`M37` / `M44-09`):** Playback-only Intel ICH AC'97 (`0x8086:0x2415`, 48 kHz stereo `S16_LE`); capture / full-duplex audio is deferred.
- **Display, Input & `win32k` (`drivers/video/`, `windows/core/win32k.c`, `M46`, `M54`, `M60`, `M67`):**
  - Automatic triple-backend display priority: **PCI `virtio-gpu` 2D** -> **UEFI GOP Linear Framebuffer** -> **Bochs BGA** (`800x600`, `1024x768`, `1280x720` at 32-bpp, double-buffered).
  - PS/2 + PCI USB xHCI 1.1 HID keyboard/mouse, kernel-backed Win32 Clipboard, 1,024-slot per-process Shadow GDI table, zero-copy DIBs, GDI batching, GIQ integer rasterizer, fixed-point ARGB compositing, per-thread input queues with key-up headroom, frosted hung windows, and standard Win32 shell contracts (`SPI_SETWORKAREA`, `SHAppBarMessage`, Z-order bands, `RegisterShellHookWindow`).
- **Driver Foundation (`base/ntos/io/`, `third_party/imported/ros-null-drv/null.c`):** M32/M66 NT-oriented driver primitives plus unmodified ReactOS `null.c` (`GPL-2.0-or-later`).

## 5. Retained Shared & PE32 Compatibility Infrastructure

Zero i386 source files have been deleted. Shared definitions (`public/include/apex_pe.h`), the PE32 loader (`base/ntos/mm/pe.c`), and 32-bit host tests/fuzzers (`tools/host_pe32test.c`, `tools/host_ldrtest.c`, `tools/host_ldrfuzz.c`) remain actively maintained and required in CI to support future PE32-on-AMD64 (`WoW64`-style) work. See `docs/I386_SHARED_CODE_AUDIT.md` and `docs/PE32_ON_AMD64_COMPATIBILITY_PLAN.md`.
