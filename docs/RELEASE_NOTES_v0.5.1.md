# Paragon OS `v0.5.1` Release Notes

**Release:** `v0.5.1` (AMD64)  
**Milestones Included:** `M51` – `M59` (all `17/17` CI qualification gates green)  
**Manual:** [`docs/PARAGON_OS_MANUAL.md`](PARAGON_OS_MANUAL.md)

## Highlights

Paragon OS `v0.5.1` expands the `v0.5.0` AMD64 NT-oriented foundation into a self-contained, networked, multi-application environment with full Win32 debugging, optical media, and a Windows-familiar command line:

1. **Out-of-the-Box `512 MiB` Integrated Runtime (`M51`, `b607792`):**
   - Expanded the default FAT32 disk image from `16 MiB` to `512 MiB` (`> 450 MiB` free headroom).
   - Integrated ICU-free upstream Qt `5.15.2` (`Qt5Core`/`Gui`/`Widgets`, `platforms\qwindows.dll`, `WO8QT.EXE`), Wine `10.0` `SHLWAPI.DLL`/`VERSION.DLL`, `15` MIT Tier 2 DLLs, and MinGW runtime DLLs directly in `\APEX\QT5\` with `COPYING.LGPL-3.0` compliance, qualified on both BGA and pure `virtio-gpu` 2D.
2. **Win NT PE64 Debugging Suite & Writable VFAT LFN (`M52`, `5f15289`):**
   - Host pre-flight PE32+ import auditor (`tools/apex_deps.py`), in-guest `[DBG_LOAD]` module-base telemetry, `[ODS]` `OutputDebugString`, `[STUB_HIT]` fallback tracing, and `.pdata`-based `[DBG_CRASH]`/`[DBG_FRAME]` crash stack-trace dumper.
   - Upgraded FAT32 from read-only LFN to full read/write VFAT LFN creation, subdirectory creation, enumeration, and orphan-free deletion (`fsck.fat -n` verified).
3. **Live Internet Connectivity & Ring 3 WinSock2 (`M53`, `2ed86c4`):**
   - Persistent kernel TCP/IPv4 service over Realtek RTL8139 (`0x10EC:0x8139`) with 4-way DHCPv4, ARP, RFC 1035 DNS, TCP/UDP sockets (`0x2000..0x200A`), and Ring 3 `WS2_32.DLL` + `IPHLPAPI.DLL` qualified over live QEMU SLIRP (`-netdev user`).
4. **USB xHCI, High-Res Display Modes & Win32 Clipboard (`M54`, `2cd7457`):**
   - PCI xHCI 1.1 (`qemu-xhci`) controller with USB HID boot keyboard/mouse and Bulk-Only Transport (`BOT`/SCSI) USB Mass Storage for FAT32 LFN and `ext2` drives.
   - Added `1024x768` and `1280x720` (32-bpp) display modes alongside `800x600` (BGA + `virtio-gpu` 2D) and a kernel-backed Win32 Clipboard (`USER32.DLL` ordinals 157–164, `CF_TEXT` ↔ `CF_UNICODETEXT`).
5. **Native File Explorer (`APEXEXP.EXE`), Task Manager (`APEXTMGR.EXE`) & `SHELL32.DLL` (`M55`, `be433df`):**
   - Source-informed Win32 PE64 File Explorer and Task Manager backed by immutable kernel telemetry snapshots (`0x2020..0x2023`), protected-PID (`0`/`4`) kill guards, and `SHELL32.DLL` (`ShellExecuteExW`, `SHGetFolderPathW`, `CommandLineToArgvW`, `SHFileOperationW`).
6. **Win NT Binary Compatibility & Cryptography Wave (`M56`, `0909ef8`):**
   - Kernel ChaCha20 CSPRNG (`0x2024..0x2025`, `RDRAND` + `RDTSC`), `BCRYPT.DLL` (CSPRNG + FIPS 180-4 SHA-256), `CRYPT32.DLL` (cert store, Base64, DPAPI envelope), `NTDLL.DLL`, and `ADVAPI32.DLL`.
7. **Browser Bring-Up (`M57`, `317df81`):**
   - Native Ring 3 HTTP/1.1 + HTML/DOM stepping-stone browser (`APEXWEB.EXE`) exercising live SLIRP TCP, VFAT LFN caching, `BCRYPT.DLL` SHA-256 digests, and Win32 Clipboard, plus `COPYING.MPL-2.0` and UXP/Firefox staging & import audit tooling (`tools/m57_browser/stage_uxp_browser.py`).
8. **Full Ring 3 `CMD.EXE` (`M58`, `e70e759`):**
   - Windows-familiar CP/M–DOS command processor (`DIR`, `CD`, `MD`, `RD`, `COPY`, `MOVE`, `REN`, `DEL`, `TYPE`, `ECHO`, `SET`, `PATH`, `CLS`, `VER`, `START`, `HELP`, `EXIT`), `.bat`/`.cmd` scripting (`:LABEL`, `GOTO`, `IF`, `CALL`, `%1..%9`), `>`/`>>` redirection, `%VAR%` expansion, and NT admin commands (`TASKLIST`, `TASKKILL`, `IPCONFIG`, `APEXCTL`).
9. **ATAPI CD-ROM & Read-Only ISO9660 `D:\` (`M59`, `b59a2eb`):**
   - Native ATAPI PIO CD-ROM driver (`0x170`/`0x1F0`, SCSI `READ(12)`) and read-only ISO9660 filesystem auto-mounted as `D:\` for both the kernel shell (`cd-info`, `cd-ls`, `cd-cat`) and Ring 3 Win32 user space.
10. **Operating & Developer Manual (`docs/PARAGON_OS_MANUAL.md`):**
    - Complete user and developer manual covering projected bare-metal & QEMU VM system requirements, File Explorer, Task Manager, `CMD.EXE`, networking, testing/debugging native Windows NT PE64 binaries, and QEMU troubleshooting.

## Invariants Preserved
- All `331` locked `v0.4.5` core DLL ordinals remain intact (WO 5 append-only contract).
- Strict kernel W^X (`EFER.NXE`), zero `KeUserModeCallback()`, and zero-leak Ring 3 teardown (WO 6).
- All `17` GitHub Actions CI workflows pass cleanly on `main`.

## Next Up (`v0.5.2`)
- **Dual Legacy BIOS + UEFI Boot:** Multiboot2 + UEFI GOP linear framebuffer + 4 GiB early direct map + GRUB `2.14` (`i386-pc` + `x86_64-efi`) + OVMF CI.
- **Interactive MBR/GPT Disk Partitioner & Formatter:** `DISKPART.EXE` + interactive GUI installer partition screen.
